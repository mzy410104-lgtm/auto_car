/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "stdio.h"
#include "stdlib.h"
#include "string.h"
#include "math.h"
#include "encoder.h"
#include "speed_pid.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
#define ESC_STOP_PULSE_US       SPEED_PID_NEUTRAL_US
#define SERVO_CENTER_PULSE_US   1500U
#define ESC_MIN_PULSE_US        1300U
#define ESC_MAX_PULSE_US        1700U
#define SERVO_MIN_PULSE_US      1000U
#define SERVO_MAX_PULSE_US      2000U
#define MAX_STEP_PULSE_US       50U
#define BENCH_TIMEOUT_MS        3000U
#define SPEED_ENTRY_WHEEL_MPS   0.02f
#define PERIODIC_I2C_TIMEOUT_MS 20U

#define BNO055_I2C_ADDRESS_7BIT  0x28U
#define BNO055_CHIP_ID_REGISTER  0x00U

#define BMP280_I2C_ADDRESS_7BIT  0x76U
#define BMP280_CHIP_ID_REGISTER  0xD0U

#define BNO055_OPR_MODE_REGISTER  0x3DU
#define BNO055_CONFIG_MODE        0x00U
#define BNO055_NDOF_MODE          0x0CU

#define BNO055_EULER_DATA_REGISTER  0x1AU
#define BNO055_EULER_SCALE           16L
#define IMU_OUTPUT_PERIOD_MS         200U

#define BNO055_CALIB_STAT_REGISTER  0x35U
#define CALIB_OUTPUT_PERIOD_MS      1000U

#define BNO055_SYS_STATUS_REGISTER  0x39U
#define BNO055_SYS_ERR_REGISTER     0x3AU

/* Contact-wheel spacing from the supplied encoder project; measure on car. */
#define ODOM_TRACK_WIDTH_M          0.202f
#define ODOM_PI_F                   3.14159265359f
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
I2C_HandleTypeDef hi2c1;

TIM_HandleTypeDef htim3;
TIM_HandleTypeDef htim4;
TIM_HandleTypeDef htim1;
TIM_HandleTypeDef htim2;

UART_HandleTypeDef huart2;

/* USER CODE BEGIN PV */

static const uint8_t pong_message[] = "PONG\n";

static uint8_t uart_rx_byte = 0U;
static uint8_t uart_line_buffer[32];
static volatile uint8_t uart_line_length = 0U;
static volatile uint8_t uart_line_ready = 0U;
static uint8_t uart_discard_line = 0U;
static uint32_t last_led_tick = 0U;

static volatile uint8_t stop_requested = 0U;
static uint8_t bench_command_active = 0U;
static uint32_t last_bench_command_tick = 0U;
static uint16_t current_esc_us = ESC_STOP_PULSE_US;
static uint16_t current_servo_us = SERVO_CENTER_PULSE_US;
static uint8_t imu_stream_enabled = 1U;
static SpeedPID speed_pid;

static uint32_t last_imu_tick = 0U;

static uint32_t last_calib_tick = 0U;

volatile float robot_x_m = 0.0f;
volatile float robot_y_m = 0.0f;
volatile float robot_theta_rad = 0.0f;
volatile float robot_theta_deg = 0.0f;
volatile float robot_theta_total_deg = 0.0f;
volatile float robot_v_mps = 0.0f;
volatile float robot_omega_rad_s = 0.0f;
static float odom_last_left_m = 0.0f;
static float odom_last_right_m = 0.0f;

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_USART2_UART_Init(void);
static void MX_TIM3_Init(void);
static void MX_TIM4_Init(void);
static void MX_I2C1_Init(void);
static void MX_TIM1_Init(void);
static void MX_TIM2_Init(void);
/* USER CODE BEGIN PFP */
static void I2C_Scan(void);
static void Sensor_ReadChipIds(void);
static void BNO055_EnableNDOF(void);
static void BNO055_PrintEuler(void);
static void BNO055_PrintCalibration(void);
static void BNO055_PrintDiagnostics(void);
static void UART_SendString(const char *str);
static void Bench_SetSafeNeutral(void);
static void Bench_PrintStatus(void);
static void Bench_PrintHelp(void);
static void Bench_ProcessCommand(void);
static void Bench_PrintOdometry(void);
static void Odometry_Update(void);
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
static void BNO055_PrintDiagnostics(void)
{
    static const uint8_t read_error[] =
        "BNO055 DIAGNOSTIC READ ERROR\r\n";

    uint8_t system_data[2];
    uint8_t operation_mode = 0U;
    char message[80];
    int message_length;

    if (HAL_I2C_Mem_Read(
            &hi2c1,
            (uint16_t)(BNO055_I2C_ADDRESS_7BIT << 1U),
            BNO055_SYS_STATUS_REGISTER,
            I2C_MEMADD_SIZE_8BIT,
            system_data,
            2U,
            PERIODIC_I2C_TIMEOUT_MS) != HAL_OK)
    {
        (void)HAL_UART_Transmit(
            &huart2,
            (uint8_t *)read_error,
            (uint16_t)(sizeof(read_error) - 1U),
            100U);
        return;
    }

    if (HAL_I2C_Mem_Read(
            &hi2c1,
            (uint16_t)(BNO055_I2C_ADDRESS_7BIT << 1U),
            BNO055_OPR_MODE_REGISTER,
            I2C_MEMADD_SIZE_8BIT,
            &operation_mode,
            1U,
            PERIODIC_I2C_TIMEOUT_MS) != HAL_OK)
    {
        (void)HAL_UART_Transmit(
            &huart2,
            (uint8_t *)read_error,
            (uint16_t)(sizeof(read_error) - 1U),
            100U);
        return;
    }

    message_length = snprintf(
        message,
        sizeof(message),
        "MODE=0x%02X SYS_STATUS=%u SYS_ERR=0x%02X\r\n",
        (unsigned int)operation_mode,
        (unsigned int)system_data[0],
        (unsigned int)system_data[1]);

    if ((message_length > 0) &&
        (message_length < (int)sizeof(message)))
    {
        (void)HAL_UART_Transmit(
            &huart2,
            (uint8_t *)message,
            (uint16_t)message_length,
            100U);
    }
}

static void I2C_Scan(void)
{
    static const uint8_t hex_digits[] = "0123456789ABCDEF";
    static const uint8_t done_message[] = "I2C SCAN DONE\r\n";
    static const uint8_t none_message[] = "I2C DEVICE NOT FOUND\r\n";

    uint8_t message[] = "I2C 0x00\r\n";
    uint8_t device_found = 0U;
    uint16_t address;

    for (address = 0x08U; address <= 0x77U; address++)
    {
        if (HAL_I2C_IsDeviceReady(
                &hi2c1,
                (uint16_t)(address << 1U),
                2U,
                20U) == HAL_OK)
        {
            device_found = 1U;

            message[6] = hex_digits[(address >> 4U) & 0x0FU];
            message[7] = hex_digits[address & 0x0FU];

            (void)HAL_UART_Transmit(
                &huart2,
                message,
                (uint16_t)(sizeof(message) - 1U),
                100U);
        }
    }

    if (device_found != 0U)
    {
        (void)HAL_UART_Transmit(
            &huart2,
            done_message,
            (uint16_t)(sizeof(done_message) - 1U),
            100U);
    }
    else
    {
        (void)HAL_UART_Transmit(
            &huart2,
            none_message,
            (uint16_t)(sizeof(none_message) - 1U),
            100U);
    }
}

static void Sensor_ReadChipIds(void)
{
    static const uint8_t hex_digits[] = "0123456789ABCDEF";
    static const uint8_t bno_error[] = "BNO055 READ ERROR\r\n";
    static const uint8_t bmp_error[] = "BMP280 READ ERROR\r\n";

    uint8_t bno_message[] = "BNO055 ID: 0x00\r\n";
    uint8_t bmp_message[] = "BMP280 ID: 0x00\r\n";
    uint8_t chip_id = 0U;

    if (HAL_I2C_Mem_Read(
            &hi2c1,
            (uint16_t)(BNO055_I2C_ADDRESS_7BIT << 1U),
            BNO055_CHIP_ID_REGISTER,
            I2C_MEMADD_SIZE_8BIT,
            &chip_id,
            1U,
            100U) == HAL_OK)
    {
        bno_message[13] = hex_digits[(chip_id >> 4U) & 0x0FU];
        bno_message[14] = hex_digits[chip_id & 0x0FU];

        (void)HAL_UART_Transmit(
            &huart2,
            bno_message,
            (uint16_t)(sizeof(bno_message) - 1U),
            100U);
    }
    else
    {
        (void)HAL_UART_Transmit(
            &huart2,
            bno_error,
            (uint16_t)(sizeof(bno_error) - 1U),
            100U);
    }

    chip_id = 0U;

    if (HAL_I2C_Mem_Read(
            &hi2c1,
            (uint16_t)(BMP280_I2C_ADDRESS_7BIT << 1U),
            BMP280_CHIP_ID_REGISTER,
            I2C_MEMADD_SIZE_8BIT,
            &chip_id,
            1U,
            100U) == HAL_OK)
    {
        bmp_message[13] = hex_digits[(chip_id >> 4U) & 0x0FU];
        bmp_message[14] = hex_digits[chip_id & 0x0FU];

        (void)HAL_UART_Transmit(
            &huart2,
            bmp_message,
            (uint16_t)(sizeof(bmp_message) - 1U),
            100U);
    }
    else
    {
        (void)HAL_UART_Transmit(
            &huart2,
            bmp_error,
            (uint16_t)(sizeof(bmp_error) - 1U),
            100U);
    }
}

static void BNO055_EnableNDOF(void)
{
    static const uint8_t hex_digits[] = "0123456789ABCDEF";
    static const uint8_t write_error[] = "BNO055 MODE WRITE ERROR\r\n";
    static const uint8_t read_error[] = "BNO055 MODE READ ERROR\r\n";

    uint8_t message[] = "BNO055 MODE: 0x00\r\n";
    uint8_t mode = BNO055_CONFIG_MODE;

    if (HAL_I2C_Mem_Write(
            &hi2c1,
            (uint16_t)(BNO055_I2C_ADDRESS_7BIT << 1U),
            BNO055_OPR_MODE_REGISTER,
            I2C_MEMADD_SIZE_8BIT,
            &mode,
            1U,
            100U) != HAL_OK)
    {
        (void)HAL_UART_Transmit(
            &huart2,
            write_error,
            (uint16_t)(sizeof(write_error) - 1U),
            100U);
        return;
    }

    HAL_Delay(20U);

    mode = BNO055_NDOF_MODE;

    if (HAL_I2C_Mem_Write(
            &hi2c1,
            (uint16_t)(BNO055_I2C_ADDRESS_7BIT << 1U),
            BNO055_OPR_MODE_REGISTER,
            I2C_MEMADD_SIZE_8BIT,
            &mode,
            1U,
            100U) != HAL_OK)
    {
        (void)HAL_UART_Transmit(
            &huart2,
            write_error,
            (uint16_t)(sizeof(write_error) - 1U),
            100U);
        return;
    }

    HAL_Delay(10U);

    mode = 0U;

    if (HAL_I2C_Mem_Read(
            &hi2c1,
            (uint16_t)(BNO055_I2C_ADDRESS_7BIT << 1U),
            BNO055_OPR_MODE_REGISTER,
            I2C_MEMADD_SIZE_8BIT,
            &mode,
            1U,
            100U) == HAL_OK)
    {
        message[15] = hex_digits[(mode >> 4U) & 0x0FU];
        message[16] = hex_digits[mode & 0x0FU];

        (void)HAL_UART_Transmit(
            &huart2,
            message,
            (uint16_t)(sizeof(message) - 1U),
            100U);
    }
    else
    {
        (void)HAL_UART_Transmit(
            &huart2,
            read_error,
            (uint16_t)(sizeof(read_error) - 1U),
            100U);
    }
}

static void BNO055_PrintEuler(void)
{
    static const uint8_t read_error[] = "BNO055 EULER READ ERROR\r\n";

    uint8_t data[6];
    int16_t heading_raw;
    int16_t roll_raw;
    int16_t pitch_raw;

    int32_t heading_cdeg;
    int32_t roll_cdeg;
    int32_t pitch_cdeg;

    char message[80];
    int message_length;

    if (HAL_I2C_Mem_Read(
            &hi2c1,
            (uint16_t)(BNO055_I2C_ADDRESS_7BIT << 1U),
            BNO055_EULER_DATA_REGISTER,
            I2C_MEMADD_SIZE_8BIT,
            data,
            6U,
            PERIODIC_I2C_TIMEOUT_MS) != HAL_OK)
    {
        (void)HAL_UART_Transmit(
            &huart2,
            (uint8_t *)read_error,
            (uint16_t)(sizeof(read_error) - 1U),
            100U);
        return;
    }

    heading_raw = (int16_t)(
        ((uint16_t)data[1] << 8U) |
        (uint16_t)data[0]);

    roll_raw = (int16_t)(
        ((uint16_t)data[3] << 8U) |
        (uint16_t)data[2]);

    pitch_raw = (int16_t)(
        ((uint16_t)data[5] << 8U) |
        (uint16_t)data[4]);

    /*
     * BNO055 produces 16 LSB per degree.
     * Convert to centidegrees:
     * 12345 means 123.45 degrees.
     */
    heading_cdeg =
        ((int32_t)heading_raw * 100L) / BNO055_EULER_SCALE;

    roll_cdeg =
        ((int32_t)roll_raw * 100L) / BNO055_EULER_SCALE;

    pitch_cdeg =
        ((int32_t)pitch_raw * 100L) / BNO055_EULER_SCALE;

    message_length = snprintf(
        message,
        sizeof(message),
        "H_cdeg=%ld R_cdeg=%ld P_cdeg=%ld\r\n",
        (long)heading_cdeg,
        (long)roll_cdeg,
        (long)pitch_cdeg);

    if ((message_length > 0) &&
        (message_length < (int)sizeof(message)))
    {
        (void)HAL_UART_Transmit(
            &huart2,
            (uint8_t *)message,
            (uint16_t)message_length,
            100U);
    }
}

void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
    if (GPIO_Pin == B1_Pin)
    {
        stop_requested = 1U;
    }
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART2)
    {
        if (uart_line_ready == 0U)
        {
            if (uart_rx_byte == (uint8_t)'\n')
            {
                if (uart_discard_line != 0U)
                {
                    uart_line_length = 0U;
                    uart_discard_line = 0U;
                }
                else
                {
                    uart_line_ready = 1U;
                }
            }
            else if (uart_rx_byte != (uint8_t)'\r' && uart_discard_line == 0U)
            {
                if (uart_rx_byte != 0U &&
                    uart_line_length < (uint8_t)(sizeof(uart_line_buffer) - 1U))
                {
                    uart_line_buffer[uart_line_length] = uart_rx_byte;
                    uart_line_length++;
                }
                else
                {
                    uart_discard_line = 1U;
                }
            }
        }
        else if (uart_rx_byte == (uint8_t)'\n')
        {
            uart_discard_line = 0U;
        }
        else
        {
            /* A line partly received while the previous reply is pending is unusable. */
            uart_discard_line = 1U;
        }

        if (HAL_UART_Receive_IT(&huart2, &uart_rx_byte, 1U) != HAL_OK)
        {
            Error_Handler();
        }
    }
}

static void BNO055_PrintCalibration(void)
{
    static const uint8_t read_error[] =
        "BNO055 CALIB READ ERROR\r\n";

    uint8_t calib_status = 0U;
    uint8_t system_status;
    uint8_t gyro_status;
    uint8_t accel_status;
    uint8_t mag_status;

    char message[64];
    int message_length;

    if (HAL_I2C_Mem_Read(
            &hi2c1,
            (uint16_t)(BNO055_I2C_ADDRESS_7BIT << 1U),
            BNO055_CALIB_STAT_REGISTER,
            I2C_MEMADD_SIZE_8BIT,
            &calib_status,
            1U,
            PERIODIC_I2C_TIMEOUT_MS) != HAL_OK)
    {
        (void)HAL_UART_Transmit(
            &huart2,
            (uint8_t *)read_error,
            (uint16_t)(sizeof(read_error) - 1U),
            100U);
        return;
    }

    system_status = (calib_status >> 6U) & 0x03U;
    gyro_status   = (calib_status >> 4U) & 0x03U;
    accel_status  = (calib_status >> 2U) & 0x03U;
    mag_status    = calib_status & 0x03U;

    message_length = snprintf(
        message,
        sizeof(message),
        "CAL SYS=%u GYR=%u ACC=%u MAG=%u\r\n",
        (unsigned int)system_status,
        (unsigned int)gyro_status,
        (unsigned int)accel_status,
        (unsigned int)mag_status);

    if ((message_length > 0) &&
        (message_length < (int)sizeof(message)))
    {
        (void)HAL_UART_Transmit(
            &huart2,
            (uint8_t *)message,
            (uint16_t)message_length,
            100U);
    }
}

static void UART_SendString(const char *str)
{
    if (str != NULL)
    {
        (void)HAL_UART_Transmit(
            &huart2,
            (uint8_t *)str,
            (uint16_t)strlen(str),
            100U);
    }
}

static void Bench_SetSafeNeutral(void)
{
    SpeedPID_Stop(&speed_pid);
    current_esc_us = ESC_STOP_PULSE_US;
    current_servo_us = SERVO_CENTER_PULSE_US;
    bench_command_active = 0U;

    __HAL_TIM_SET_COMPARE(&htim4, TIM_CHANNEL_1, ESC_STOP_PULSE_US);
    __HAL_TIM_SET_COMPARE(&htim3, TIM_CHANNEL_2, SERVO_CENTER_PULSE_US);
}

static void Bench_PrintStatus(void)
{
    char message[96];
    int len = snprintf(
        message,
        sizeof(message),
        "STATUS ARMED=%u ESC_US=%u SERVO_US=%u STREAM=%u TIMEOUT_MS=%u\r\n",
        (unsigned int)bench_command_active,
        (unsigned int)current_esc_us,
        (unsigned int)current_servo_us,
        (unsigned int)imu_stream_enabled,
        (unsigned int)(speed_pid.target_mmps != 0U ?
                       SPEED_PID_COMMAND_TIMEOUT_MS : BENCH_TIMEOUT_MS));

    if ((len > 0) && (len < (int)sizeof(message)))
    {
        (void)HAL_UART_Transmit(&huart2, (uint8_t *)message, (uint16_t)len, 100U);
    }
}

static void Bench_PrintSpeedStatus(void)
{
    char message[192];
    int len = snprintf(
        message, sizeof(message),
        "SPEED MODE=%s TARGET_MMPS=%u MEASURED_MMPS=%ld ESC_US=%u KP_MILLI=%u KI_MILLI=%u "
        "FAULT=%s KD_MILLI=%u P_US=%ld I_US=%ld D_US=%ld\r\n",
        speed_pid.target_mmps != 0U ? "ACTIVE" : "OFF",
        (unsigned int)speed_pid.target_mmps,
        (long)speed_pid.measured_mmps,
        (unsigned int)current_esc_us,
        (unsigned int)speed_pid.kp_milli,
        (unsigned int)speed_pid.ki_milli,
        SpeedPID_FaultName(speed_pid.fault),
        (unsigned int)speed_pid.kd_milli,
        (long)speed_pid.proportional_us,
        (long)speed_pid.integral_us,
        (long)speed_pid.derivative_us);

    if (len > 0 && len < (int)sizeof(message))
        UART_SendString(message);
}

static void Bench_SetSpeedTarget(const char *arg)
{
    char *end;
    long target = strtol(arg, &end, 10);
    uint32_t now = HAL_GetTick();

    if (end == arg || *end != '\0' || target < 0L ||
        (target != 0L && (target < (long)SPEED_PID_MIN_MMPS ||
                          target > (long)SPEED_PID_MAX_MMPS)))
    {
        UART_SendString("ERR SPEED RANGE 0 OR 100..200 mm/s\r\n");
        return;
    }
    if (target == 0L)
    {
        Bench_SetSafeNeutral();
        Bench_PrintSpeedStatus();
        return;
    }
    if (bench_command_active == 0U)
    {
        UART_SendString("ERR NOT ARMED\r\n");
        return;
    }
    if (speed_pid.target_mmps == 0U)
    {
        if (current_esc_us != ESC_STOP_PULSE_US || current_servo_us != SERVO_CENTER_PULSE_US)
        {
            UART_SendString("ERR CENTER FIRST\r\n");
            return;
        }
        /* Both timers must have delivered a recent sample with the vehicle stopped. */
        if (now - encoder_left.previous_time >= SPEED_PID_SAMPLE_TIMEOUT_MS ||
            now - encoder_right.previous_time >= SPEED_PID_SAMPLE_TIMEOUT_MS ||
            !(fabsf(encoder_left.speed_mps) <= SPEED_ENTRY_WHEEL_MPS &&
              fabsf(encoder_right.speed_mps) <= SPEED_ENTRY_WHEEL_MPS))
        {
            UART_SendString("ERR SPEED NEEDS FRESH STATIONARY ENCODERS\r\n");
            return;
        }
    }
    if (!SpeedPID_SetTarget(&speed_pid, (uint16_t)target, now))
    {
        Bench_SetSafeNeutral();
        UART_SendString("ERR SPEED FAULT; CHECK SPEED? AND REARM\r\n");
        return;
    }
    Bench_PrintSpeedStatus();
}

static bool Bench_ReadGain(const char **arg, uint16_t *gain)
{
    char *end;
    long value = strtol(*arg, &end, 10);
    if (end == *arg || value < 0L || value > (long)SPEED_PID_MAX_GAIN_MILLI)
        return false;
    *arg = end;
    *gain = (uint16_t)value;
    return true;
}

static void Bench_SetSpeedGains(const char *arg)
{
    uint16_t kp, ki, kd = 0U;

    if (bench_command_active != 0U)
    {
        UART_SendString("ERR DISARM BEFORE SPEED_GAINS\r\n");
        return;
    }
    if (!Bench_ReadGain(&arg, &kp) || *arg != ' ' || !Bench_ReadGain(&arg, &ki) ||
        (*arg == ' ' && !Bench_ReadGain(&arg, &kd)) || *arg != '\0')
    {
        UART_SendString("ERR SPEED_GAINS KP KI [KD]; EACH 0..1000\r\n");
        return;
    }
    if (!SpeedPID_SetGains(&speed_pid, kp, ki, kd))
    {
        UART_SendString("ERR SPEED_GAINS KP OR KI MUST BE POSITIVE\r\n");
        return;
    }
    Bench_PrintSpeedStatus();
}

static void Odometry_Update(void)
{
    float left_m = encoder_left.distance_m;
    float right_m = encoder_right.distance_m;
    float dL = left_m - odom_last_left_m;
    float dR = right_m - odom_last_right_m;
    float ds;
    float dtheta;
    float theta_mid;

    odom_last_left_m = left_m;
    odom_last_right_m = right_m;
    robot_v_mps = (encoder_left.speed_mps + encoder_right.speed_mps) * 0.5f;
    robot_omega_rad_s = (encoder_right.speed_mps - encoder_left.speed_mps) /
                        ODOM_TRACK_WIDTH_M;
    if (dL == 0.0f && dR == 0.0f)
        return;

    ds = (dL + dR) * 0.5f;
    dtheta = (dR - dL) / ODOM_TRACK_WIDTH_M;
    theta_mid = robot_theta_rad + dtheta * 0.5f;
    robot_x_m += ds * cosf(theta_mid);
    robot_y_m += ds * sinf(theta_mid);
    robot_theta_total_deg += dtheta * 180.0f / ODOM_PI_F;
    robot_theta_rad += dtheta;
    while (robot_theta_rad > ODOM_PI_F)
        robot_theta_rad -= 2.0f * ODOM_PI_F;
    while (robot_theta_rad <= -ODOM_PI_F)
        robot_theta_rad += 2.0f * ODOM_PI_F;
    robot_theta_deg = robot_theta_rad * 180.0f / ODOM_PI_F;
}

static void Bench_PrintOdometry(void)
{
    char message[180];
    int message_length = snprintf(
        message, sizeof(message),
        "ODOM L_MMPS=%ld R_MMPS=%ld L_MM=%ld R_MM=%ld X_MM=%ld Y_MM=%ld HEADING_CDEG=%ld TOTAL_CDEG=%ld\r\n",
        (long)(encoder_left.speed_mps * 1000.0f),
        (long)(encoder_right.speed_mps * 1000.0f),
        (long)(encoder_left.distance_m * 1000.0f),
        (long)(encoder_right.distance_m * 1000.0f),
        (long)(robot_x_m * 1000.0f),
        (long)(robot_y_m * 1000.0f),
        (long)(robot_theta_deg * 100.0f),
        (long)(robot_theta_total_deg * 100.0f));
    if ((message_length > 0) && (message_length < (int)sizeof(message)))
        UART_SendString(message);
}

static void Bench_PrintHelp(void)
{
    UART_SendString(
        "BENCH COMMANDS:\r\n"
        "ARM             enable one short test sequence\r\n"
        "ESC <1300..1700> max 50 us change per command\r\n"
        "SERVO <1000..2000> max 50 us change per command\r\n"
        "CENTER          ESC and servo to 1500 us, disarm\r\n"
        "STOP            same as CENTER; always accepted\r\n"
        "STATUS           print current state\r\n"
        "ODOM             print wheel speeds and odometry\r\n"
        "SPEED <100..200> forward mm/s; resend within 500 ms\r\n"
        "SPEED 0          neutral and disarm\r\n"
        "SPEED?           speed mode, gains and fault\r\n"
        "SPEED_GAINS KP KI [KD]  set x1000 gains while disarmed\r\n"
        "STREAM ON|OFF    enable or mute IMU messages\r\n"
        "HELP             print this list\r\n"
        "Manual PWM timeout: 3000 ms. Speed mode timeout: 500 ms.\r\n");
}

static void Bench_ProcessCommand(void)
{
    char cmd[32];
    uint8_t len = uart_line_length;

    if (len >= sizeof(cmd))
    {
        len = (uint8_t)(sizeof(cmd) - 1U);
    }
    memcpy(cmd, (const void *)uart_line_buffer, len);
    cmd[len] = '\0';
    uart_line_length = 0U;
    uart_line_ready = 0U;

    if (strcmp(cmd, "PING") == 0)
    {
        (void)HAL_UART_Transmit(
            &huart2,
            (uint8_t *)pong_message,
            (uint16_t)(sizeof(pong_message) - 1U),
            100U);
    }
    else if (strcmp(cmd, "HELP") == 0)
    {
        Bench_PrintHelp();
    }
    else if (strcmp(cmd, "STATUS") == 0)
    {
        Bench_PrintStatus();
    }
    else if (strcmp(cmd, "ODOM") == 0)
    {
        Bench_PrintOdometry();
    }
    else if (strcmp(cmd, "SPEED?") == 0)
    {
        Bench_PrintSpeedStatus();
    }
    else if (strncmp(cmd, "SPEED ", 6U) == 0)
    {
        Bench_SetSpeedTarget(&cmd[6]);
    }
    else if (strncmp(cmd, "SPEED_GAINS ", 12U) == 0)
    {
        Bench_SetSpeedGains(&cmd[12]);
    }
    else if ((strcmp(cmd, "STOP") == 0) || (strcmp(cmd, "CENTER") == 0))
    {
        Bench_SetSafeNeutral();
        UART_SendString("OK SAFE ESC=1500 SERVO=1500 DISARMED\r\n");
    }
    else if (strcmp(cmd, "STREAM ON") == 0)
    {
        imu_stream_enabled = 1U;
        UART_SendString("OK STREAM=1\r\n");
    }
    else if (strcmp(cmd, "STREAM OFF") == 0)
    {
        imu_stream_enabled = 0U;
        UART_SendString("OK STREAM=0\r\n");
    }
    else if (strcmp(cmd, "ARM") == 0)
    {
        if (speed_pid.target_mmps != 0U)
        {
            UART_SendString("ERR SPEED ACTIVE; SEND STOP\r\n");
        }
        else if ((current_esc_us != ESC_STOP_PULSE_US) ||
            (current_servo_us != SERVO_CENTER_PULSE_US))
        {
            UART_SendString("ERR CENTER FIRST\r\n");
        }
        else
        {
            speed_pid.fault = SPEED_PID_OK;
            bench_command_active = 1U;
            last_bench_command_tick = HAL_GetTick();
            UART_SendString("OK ARMED FOR 3000 ms\r\n");
        }
    }
    else if (strncmp(cmd, "ESC ", 4U) == 0)
    {
        char *endptr = NULL;
        long target = strtol(&cmd[4], &endptr, 10);
        long diff;

        if (speed_pid.target_mmps != 0U)
        {
            UART_SendString("ERR SPEED ACTIVE; SEND STOP\r\n");
        }
        else if (bench_command_active == 0U)
        {
            UART_SendString("ERR NOT ARMED\r\n");
        }
        else if ((endptr == &cmd[4]) || (*endptr != '\0') ||
                 (target < (long)ESC_MIN_PULSE_US) ||
                 (target > (long)ESC_MAX_PULSE_US))
        {
            UART_SendString("ERR ESC RANGE 1300..1700\r\n");
        }
        else
        {
            diff = target - (long)current_esc_us;
            if (diff < 0L)
            {
                diff = -diff;
            }
            if (diff > (long)MAX_STEP_PULSE_US)
            {
                UART_SendString("ERR ESC STEP MAX 50 us\r\n");
            }
            else
            {
                current_esc_us = (uint16_t)target;
                __HAL_TIM_SET_COMPARE(&htim4, TIM_CHANNEL_1, current_esc_us);
                last_bench_command_tick = HAL_GetTick();
                Bench_PrintStatus();
            }
        }
    }
    else if (strncmp(cmd, "SERVO ", 6U) == 0)
    {
        char *endptr = NULL;
        long target = strtol(&cmd[6], &endptr, 10);
        long diff;

        if (speed_pid.target_mmps != 0U)
        {
            UART_SendString("ERR SPEED ACTIVE; SEND STOP\r\n");
        }
        else if (bench_command_active == 0U)
        {
            UART_SendString("ERR NOT ARMED\r\n");
        }
        else if ((endptr == &cmd[6]) || (*endptr != '\0') ||
                 (target < (long)SERVO_MIN_PULSE_US) ||
                 (target > (long)SERVO_MAX_PULSE_US))
        {
            UART_SendString("ERR SERVO RANGE 1000..2000\r\n");
        }
        else
        {
            diff = target - (long)current_servo_us;
            if (diff < 0L)
            {
                diff = -diff;
            }
            if (diff > (long)MAX_STEP_PULSE_US)
            {
                UART_SendString("ERR SERVO STEP MAX 50 us\r\n");
            }
            else
            {
                current_servo_us = (uint16_t)target;
                __HAL_TIM_SET_COMPARE(&htim3, TIM_CHANNEL_2, current_servo_us);
                last_bench_command_tick = HAL_GetTick();
                Bench_PrintStatus();
            }
        }
    }
    else if (len > 0U)
    {
        UART_SendString("ERR UNKNOWN; SEND HELP\r\n");
    }
}
/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_USART2_UART_Init();
  MX_TIM3_Init();
  MX_TIM4_Init();
  MX_I2C1_Init();
  MX_TIM1_Init();
  MX_TIM2_Init();
  /* USER CODE BEGIN 2 */
  SpeedPID_Init(&speed_pid);
  if (Encoder_Start(&encoder_left, &htim2, -1) != HAL_OK)
  {
    Error_Handler();
  }
  if (Encoder_Start(&encoder_right, &htim1, 1) != HAL_OK)
  {
    Error_Handler();
  }
	if (HAL_UART_Receive_IT(&huart2, &uart_rx_byte, 1U) != HAL_OK)
	{
    Error_Handler();
	}
	if (HAL_TIM_PWM_Start(&htim3, TIM_CHANNEL_2) != HAL_OK)
	{
    Error_Handler();
	}
  __HAL_TIM_SET_COMPARE(
    &htim3,
    TIM_CHANNEL_2,
    SERVO_CENTER_PULSE_US
  );

	HAL_Delay(700);
	I2C_Scan();
	Sensor_ReadChipIds();
	BNO055_EnableNDOF();


	if (HAL_TIM_PWM_Start(&htim4, TIM_CHANNEL_1) != HAL_OK)
	{
    Error_Handler();
	}
  __HAL_TIM_SET_COMPARE(
    &htim4,
    TIM_CHANNEL_1,
    ESC_STOP_PULSE_US
  );
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
	while (1)
	{
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
    uint32_t now = HAL_GetTick();
    bool left_updated = Encoder_Update(&encoder_left, now);
    bool right_updated = Encoder_Update(&encoder_right, now);

    if (left_updated || right_updated)
        Odometry_Update();

		if (stop_requested != 0U)
		{
			Bench_SetSafeNeutral();
			stop_requested = 0U;
			uart_line_length = 0U;
			uart_line_ready = 0U;
		}
		else if (speed_pid.target_mmps != 0U)
		{
			if (left_updated && right_updated)
			{
				SpeedPID_Step(&speed_pid, now, encoder_left.speed_mps * 1000.0f,
				             encoder_right.speed_mps * 1000.0f);
			}
			else
			{
				SpeedPID_CheckTimeouts(&speed_pid, now);
			}
			if (speed_pid.fault != SPEED_PID_OK)
			{
				Bench_SetSafeNeutral();
			}
		}
		else if (bench_command_active != 0U &&
		         now - last_bench_command_tick >= BENCH_TIMEOUT_MS)
		{
			Bench_SetSafeNeutral();
		}

		if (uart_line_ready != 0U)
		{
			Bench_ProcessCommand();
		}
		if (speed_pid.target_mmps != 0U && stop_requested == 0U)
		{
			SpeedPID_CheckTimeouts(&speed_pid, HAL_GetTick());
			if (speed_pid.fault != SPEED_PID_OK)
			{
				Bench_SetSafeNeutral();
			}
			else if (current_esc_us != speed_pid.pwm_us)
			{
				current_esc_us = speed_pid.pwm_us;
				__HAL_TIM_SET_COMPARE(&htim4, TIM_CHANNEL_1, current_esc_us);
			}
		}

		if ((HAL_GetTick() - last_led_tick) >= 500U)
		{
			last_led_tick = HAL_GetTick();
			HAL_GPIO_TogglePin(LD2_GPIO_Port, LD2_Pin);
		}
		if ((imu_stream_enabled != 0U) &&
		    ((HAL_GetTick() - last_imu_tick) >= IMU_OUTPUT_PERIOD_MS))
		{
			last_imu_tick = HAL_GetTick();
			BNO055_PrintEuler();
		}

		if ((imu_stream_enabled != 0U) &&
		    ((HAL_GetTick() - last_calib_tick) >= CALIB_OUTPUT_PERIOD_MS))
		{
			last_calib_tick = HAL_GetTick();
			BNO055_PrintCalibration();
			BNO055_PrintDiagnostics();
		}

  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI_DIV2;
  RCC_OscInitStruct.PLL.PLLMUL = RCC_PLL_MUL16;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief I2C1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_I2C1_Init(void)
{

  /* USER CODE BEGIN I2C1_Init 0 */

  /* USER CODE END I2C1_Init 0 */

  /* USER CODE BEGIN I2C1_Init 1 */

  /* USER CODE END I2C1_Init 1 */
  hi2c1.Instance = I2C1;
  hi2c1.Init.ClockSpeed = 100000;
  hi2c1.Init.DutyCycle = I2C_DUTYCYCLE_2;
  hi2c1.Init.OwnAddress1 = 0;
  hi2c1.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
  hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
  hi2c1.Init.OwnAddress2 = 0;
  hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
  hi2c1.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
  if (HAL_I2C_Init(&hi2c1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN I2C1_Init 2 */

  /* USER CODE END I2C1_Init 2 */

}

/**
  * @brief TIM1 Initialization Function (right encoder, PA8/PA9)
  * @param None
  * @retval None
  */
static void MX_TIM1_Init(void)
{
  TIM_Encoder_InitTypeDef sConfig = {0};

  htim1.Instance = TIM1;
  htim1.Init.Prescaler = 0;
  htim1.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim1.Init.Period = 65535;
  htim1.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim1.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  sConfig.EncoderMode = TIM_ENCODERMODE_TI12;
  sConfig.IC1Polarity = TIM_ICPOLARITY_RISING;
  sConfig.IC1Selection = TIM_ICSELECTION_DIRECTTI;
  sConfig.IC1Prescaler = TIM_ICPSC_DIV1;
  sConfig.IC1Filter = 0;
  sConfig.IC2Polarity = TIM_ICPOLARITY_RISING;
  sConfig.IC2Selection = TIM_ICSELECTION_DIRECTTI;
  sConfig.IC2Prescaler = TIM_ICPSC_DIV1;
  sConfig.IC2Filter = 0;
  if (HAL_TIM_Encoder_Init(&htim1, &sConfig) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief TIM2 Initialization Function (left encoder, PA0/PA1)
  * @param None
  * @retval None
  */
static void MX_TIM2_Init(void)
{
  TIM_Encoder_InitTypeDef sConfig = {0};

  htim2.Instance = TIM2;
  htim2.Init.Prescaler = 0;
  htim2.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim2.Init.Period = 65535;
  htim2.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim2.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  sConfig.EncoderMode = TIM_ENCODERMODE_TI12;
  sConfig.IC1Polarity = TIM_ICPOLARITY_RISING;
  sConfig.IC1Selection = TIM_ICSELECTION_DIRECTTI;
  sConfig.IC1Prescaler = TIM_ICPSC_DIV1;
  sConfig.IC1Filter = 0;
  sConfig.IC2Polarity = TIM_ICPOLARITY_RISING;
  sConfig.IC2Selection = TIM_ICSELECTION_DIRECTTI;
  sConfig.IC2Prescaler = TIM_ICPSC_DIV1;
  sConfig.IC2Filter = 0;
  if (HAL_TIM_Encoder_Init(&htim2, &sConfig) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief TIM3 Initialization Function
  * @param None
  * @retval None
  */
static void MX_TIM3_Init(void)
{

  /* USER CODE BEGIN TIM3_Init 0 */

  /* USER CODE END TIM3_Init 0 */

  TIM_MasterConfigTypeDef sMasterConfig = {0};
  TIM_OC_InitTypeDef sConfigOC = {0};

  /* USER CODE BEGIN TIM3_Init 1 */

  /* USER CODE END TIM3_Init 1 */
  htim3.Instance = TIM3;
  htim3.Init.Prescaler = 63;
  htim3.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim3.Init.Period = 19999;
  htim3.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim3.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_PWM_Init(&htim3) != HAL_OK)
  {
    Error_Handler();
  }
  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim3, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
  sConfigOC.OCMode = TIM_OCMODE_PWM1;
  sConfigOC.Pulse = 1500;
  sConfigOC.OCPolarity = TIM_OCPOLARITY_HIGH;
  sConfigOC.OCFastMode = TIM_OCFAST_DISABLE;
  if (HAL_TIM_PWM_ConfigChannel(&htim3, &sConfigOC, TIM_CHANNEL_2) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN TIM3_Init 2 */

  /* USER CODE END TIM3_Init 2 */
  HAL_TIM_MspPostInit(&htim3);

}

/**
  * @brief TIM4 Initialization Function
  * @param None
  * @retval None
  */
static void MX_TIM4_Init(void)
{

  /* USER CODE BEGIN TIM4_Init 0 */

  /* USER CODE END TIM4_Init 0 */

  TIM_MasterConfigTypeDef sMasterConfig = {0};
  TIM_OC_InitTypeDef sConfigOC = {0};

  /* USER CODE BEGIN TIM4_Init 1 */

  /* USER CODE END TIM4_Init 1 */
  htim4.Instance = TIM4;
  htim4.Init.Prescaler = 63;
  htim4.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim4.Init.Period = 19999;
  htim4.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim4.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_PWM_Init(&htim4) != HAL_OK)
  {
    Error_Handler();
  }
  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim4, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
  sConfigOC.OCMode = TIM_OCMODE_PWM1;
  sConfigOC.Pulse = 1500;
  sConfigOC.OCPolarity = TIM_OCPOLARITY_HIGH;
  sConfigOC.OCFastMode = TIM_OCFAST_DISABLE;
  if (HAL_TIM_PWM_ConfigChannel(&htim4, &sConfigOC, TIM_CHANNEL_1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN TIM4_Init 2 */

  /* USER CODE END TIM4_Init 2 */
  HAL_TIM_MspPostInit(&htim4);

}

/**
  * @brief USART2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART2_UART_Init(void)
{

  /* USER CODE BEGIN USART2_Init 0 */

  /* USER CODE END USART2_Init 0 */

  /* USER CODE BEGIN USART2_Init 1 */

  /* USER CODE END USART2_Init 1 */
  huart2.Instance = USART2;
  huart2.Init.BaudRate = 115200;
  huart2.Init.WordLength = UART_WORDLENGTH_8B;
  huart2.Init.StopBits = UART_STOPBITS_1;
  huart2.Init.Parity = UART_PARITY_NONE;
  huart2.Init.Mode = UART_MODE_TX_RX;
  huart2.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart2.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart2) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART2_Init 2 */

  /* USER CODE END USART2_Init 2 */

}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  /* USER CODE BEGIN MX_GPIO_Init_1 */

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin : B1_Pin */
  GPIO_InitStruct.Pin = B1_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_RISING;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(B1_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pin : LD2_Pin */
  GPIO_InitStruct.Pin = LD2_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(LD2_GPIO_Port, &GPIO_InitStruct);

  /* EXTI interrupt init*/
  HAL_NVIC_SetPriority(EXTI15_10_IRQn, 0, 0);
  HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  if (htim4.Instance == TIM4)
  {
    __HAL_TIM_SET_COMPARE(&htim4, TIM_CHANNEL_1, ESC_STOP_PULSE_US);
  }
  if (htim3.Instance == TIM3)
  {
    __HAL_TIM_SET_COMPARE(&htim3, TIM_CHANNEL_2, SERVO_CENTER_PULSE_US);
  }
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
