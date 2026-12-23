#include <ch32v00x.h>
#include <debug.h>

#ifndef I2C_ADDRESS
#error "Define the 7-bit I2C_ADDRESS in platformio.ini"
#elif I2C_ADDRESS < 0x08 || I2C_ADDRESS > 0x77
#error "I2C_ADDRESS must be a 7-bit address from 0x08 to 0x77"
#endif

#define SENSOR_COUNT 4
#define FIRMWARE_VERSION 1
#if FIRMWARE_VERSION < 0 || FIRMWARE_VERSION > 65535
#error "FIRMWARE_VERSION must fit in 16 bits"
#endif
#define REGISTER_SIZE (SENSOR_COUNT * 2)
#define VERSION_REGISTER 0x10
#define ADC_SAMPLES 8

static volatile uint16_t measurements[SENSOR_COUNT] = {0};
static uint8_t read_snapshot[REGISTER_SIZE];
static uint8_t register_pointer;
static uint8_t expecting_pointer;
static uint8_t transmitting;

#define I2C_BUS_ERRORS (I2C_STAR1_BERR | I2C_STAR1_ARLO | \
                       I2C_STAR1_OVR | I2C_STAR1_PECERR)

void NMI_Handler(void) __attribute__((interrupt("WCH-Interrupt-fast")));
void HardFault_Handler(void) __attribute__((interrupt("WCH-Interrupt-fast")));
void I2C1_EV_IRQHandler(void) __attribute__((interrupt("WCH-Interrupt-fast")));
void I2C1_ER_IRQHandler(void) __attribute__((interrupt("WCH-Interrupt-fast")));

static void init_mux(void)
{
    GPIO_InitTypeDef gpio = {0};

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOD | RCC_APB2Periph_GPIOA, ENABLE);
    GPIO_ResetBits(GPIOD, GPIO_Pin_6);
    GPIO_ResetBits(GPIOA, GPIO_Pin_2);
    gpio.GPIO_Mode = GPIO_Mode_Out_PP;
    gpio.GPIO_Speed = GPIO_Speed_10MHz;
    gpio.GPIO_Pin = GPIO_Pin_6;
    GPIO_Init(GPIOD, &gpio);
    gpio.GPIO_Pin = GPIO_Pin_2;
    GPIO_Init(GPIOA, &gpio);
}

static void init_adc(void)
{
    GPIO_InitTypeDef gpio = {0};
    ADC_InitTypeDef adc = {0};

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOC | RCC_APB2Periph_ADC1, ENABLE);
    RCC_ADCCLKConfig(RCC_PCLK2_Div8);
    gpio.GPIO_Pin = GPIO_Pin_4;
    gpio.GPIO_Mode = GPIO_Mode_AIN;
    GPIO_Init(GPIOC, &gpio);

    ADC_DeInit(ADC1);
    adc.ADC_Mode = ADC_Mode_Independent;
    adc.ADC_ExternalTrigConv = ADC_ExternalTrigConv_None;
    adc.ADC_DataAlign = ADC_DataAlign_Right;
    adc.ADC_NbrOfChannel = 1;
    ADC_Init(ADC1, &adc);
    ADC_RegularChannelConfig(ADC1, ADC_Channel_2, 1, ADC_SampleTime_241Cycles);
    ADC_Calibration_Vol(ADC1, ADC_CALVOL_50PERCENT);
    ADC_Cmd(ADC1, ENABLE);
    ADC_ResetCalibration(ADC1);
    while (ADC_GetResetCalibrationStatus(ADC1)) {}
    ADC_StartCalibration(ADC1);
    while (ADC_GetCalibrationStatus(ADC1)) {}
}

static uint16_t adc_conversion(void)
{
    ADC_SoftwareStartConvCmd(ADC1, ENABLE);
    while (ADC_GetFlagStatus(ADC1, ADC_FLAG_EOC) == RESET) {}
    return ADC_GetConversionValue(ADC1);
}

static uint16_t read_sensor(uint8_t sensor)
{
    uint16_t sum = 0;
    uint8_t i;

    GPIO_WriteBit(GPIOD, GPIO_Pin_6, (sensor & 1) ? Bit_SET : Bit_RESET);
    GPIO_WriteBit(GPIOA, GPIO_Pin_2, (sensor & 2) ? Bit_SET : Bit_RESET);
    Delay_Us(20);
    (void)adc_conversion();
    for (i = 0; i < ADC_SAMPLES; ++i) {
        sum += adc_conversion();
    }
    return (sum + ADC_SAMPLES / 2) / ADC_SAMPLES;
}

static void update_measurements(void)
{
    uint16_t next[SENSOR_COUNT];
    uint8_t i;

    for (i = 0; i < SENSOR_COUNT; ++i) {
        next[i] = read_sensor(i);
    }

    /* Publish a complete scan atomically with respect to the I2C ISR. */
    __disable_irq();
    for (i = 0; i < SENSOR_COUNT; ++i) {
        measurements[i] = next[i];
    }
    __enable_irq();
}

static void reset_i2c(void)
{
    I2C_InitTypeDef i2c = {0};

    I2C_DeInit(I2C1);
    transmitting = 0;
    expecting_pointer = 0;
    register_pointer = 0;
    i2c.I2C_ClockSpeed = 100000;
    i2c.I2C_Mode = I2C_Mode_I2C;
    i2c.I2C_DutyCycle = I2C_DutyCycle_2;
    i2c.I2C_OwnAddress1 = I2C_ADDRESS << 1;
    i2c.I2C_Ack = I2C_Ack_Enable;
    i2c.I2C_AcknowledgedAddress = I2C_AcknowledgedAddress_7bit;
    I2C_Init(I2C1, &i2c);
    I2C_Cmd(I2C1, ENABLE);
    I2C_ITConfig(I2C1, I2C_IT_EVT | I2C_IT_ERR, ENABLE);
}

static void init_i2c(void)
{
    GPIO_InitTypeDef gpio = {0};
    NVIC_InitTypeDef irq = {0};

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOC | RCC_APB2Periph_AFIO, ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_I2C1, ENABLE);
    gpio.GPIO_Pin = GPIO_Pin_1 | GPIO_Pin_2;
    gpio.GPIO_Mode = GPIO_Mode_AF_OD;
    gpio.GPIO_Speed = GPIO_Speed_10MHz;
    GPIO_Init(GPIOC, &gpio);

    reset_i2c();

    irq.NVIC_IRQChannelCmd = ENABLE;
    irq.NVIC_IRQChannel = I2C1_EV_IRQn;
    NVIC_Init(&irq);
    irq.NVIC_IRQChannel = I2C1_ER_IRQn;
    NVIC_Init(&irq);
}

static void finish_i2c_transaction(void)
{
    transmitting = 0;
    expecting_pointer = 0;
    I2C_AcknowledgeConfig(I2C1, ENABLE);
    I2C_ITConfig(I2C1, I2C_IT_BUF, DISABLE);
}

static void send_i2c_byte(void)
{
    uint8_t value = 0xff;
    if (register_pointer < REGISTER_SIZE) {
        value = read_snapshot[register_pointer++];
    } else if (register_pointer == VERSION_REGISTER) {
        value = (uint8_t)(FIRMWARE_VERSION & 0xff);
        ++register_pointer;
    } else if (register_pointer == VERSION_REGISTER + 1) {
        value = (uint8_t)(FIRMWARE_VERSION >> 8);
        ++register_pointer;
    }
    I2C_SendData(I2C1, value);
}

static void handle_i2c_interrupt(void)
{
    uint16_t status = I2C1->STAR1;

    if (status & I2C_BUS_ERRORS) {
        reset_i2c();
        return;
    }
    if (status & I2C_STAR1_AF) {
        /* A master's final NACK is the normal end of a slave read. */
        I2C1->STAR1 = (uint16_t)~I2C_STAR1_AF;
        finish_i2c_transaction();
        register_pointer = 0;
        status = I2C1->STAR1;
    }

    if (status & I2C_STAR1_RXNE) {
        uint8_t value = I2C_ReceiveData(I2C1);
        if (expecting_pointer &&
            (value < REGISTER_SIZE || value == VERSION_REGISTER ||
             value == VERSION_REGISTER + 1)) {
            register_pointer = value;
            expecting_pointer = 0;
        } else {
            I2C_AcknowledgeConfig(I2C1, DISABLE);
        }
    }

    if (status & I2C_STAR1_STOPF) {
        I2C1->CTLR1 |= I2C_CTLR1_ACK;
        finish_i2c_transaction();
    }

    if (status & I2C_STAR1_ADDR) {
        /* Keep clock stretching active while preparing the snapshot. */
        uint8_t i;
        for (i = 0; i < SENSOR_COUNT; ++i) {
            uint16_t value = measurements[i];
            read_snapshot[2 * i] = (uint8_t)value;
            read_snapshot[2 * i + 1] = (uint8_t)(value >> 8);
        }
        transmitting = (I2C1->STAR2 & I2C_STAR2_TRA) != 0;
        expecting_pointer = !transmitting;
        I2C_AcknowledgeConfig(I2C1, ENABLE);
        if (transmitting) {
            I2C_ITConfig(I2C1, I2C_IT_BUF, DISABLE);
            send_i2c_byte();
        } else {
            I2C_ITConfig(I2C1, I2C_IT_BUF, ENABLE);
        }
        return;
    }

    /* Wait for each ACK before queuing another byte: no stale byte after NACK. */
    if (transmitting && (status & I2C_STAR1_BTF)) {
        send_i2c_byte();
    }
}

void I2C1_EV_IRQHandler(void)
{
    handle_i2c_interrupt();
}

void I2C1_ER_IRQHandler(void)
{
    handle_i2c_interrupt();
}

int main(void)
{
    SystemCoreClockUpdate();
    Delay_Init();
    init_mux();
    init_adc();
    update_measurements();
    init_i2c();

    while (1) {
        update_measurements();
    }
}

void NMI_Handler(void) {}

void HardFault_Handler(void)
{
    while (1) {}
}
