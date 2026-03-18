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
#include "i2c.h"
#include "tim.h"
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "string.h" // 用于 memcmp, memcpy
#include "stdio.h"  // 用于 printf 调试
#include "math.h"
#include "oled.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */
#define FRAME_HEADER 0xAA // 定义帧头
#define PACKET_LENGTH 9   // 总长度: 1(头) + 7(数据) + 1(校验)

#define RX_STATE_WAIT_START 0    // 等待特征字节 0xAA
#define RX_STATE_LOCATION 1      // 接收
#define RX_STATE_LOCATION_CHAR 2 // 接收
#define RX_STATE_CHARA3 3        // 接收
#define RX_STATE_CHARA4 4        // 接收
#define RX_STATE_CHARA5 5        // 接收
#define RX_STATE_CHARA6 6        // 接收
#define RX_STATE_CHARA7 7        // 接收
// ================= 配置参数 =================
#define MAX_CARS 20       // 最多同时记录多少辆车
#define PLATE_LENGTH 7    // 车牌固定长度
#define UART_TIMEOUT 1000 // 串口超时时间
// ================= 时间管理结构体 =================
typedef struct
{
  uint8_t hour;
  uint8_t minute;
  uint8_t second;
  uint32_t totalSec; // 从系统启动开始的总秒数（用于计算停车时长）
} SoftClock_t;

SoftClock_t sClock; // 全局时钟变量

// ================= 车辆管理结构体 =================
typedef struct
{
  uint8_t plate[PLATE_LENGTH];
  uint32_t enterSec;    // 入场时的总秒数
  uint8_t enterTime[3]; // 入场时的时分秒 [时, 分, 秒]
  uint8_t leaveTime[3]; // 出场时的时分秒
  uint32_t durationSec;
  float fee;
  uint8_t isActive;
} CarRecord;

CarRecord carList[MAX_CARS];
uint8_t carCount = 0;

// --- 计费规则 ---
#define FREE_TIME_MIN 15
#define FIRST_STAGE_MAX 120
#define FIRST_FEE 5
#define ADDITIONAL_FEE 2
// ================= 数据结构 =================

uint8_t uartRxState = RX_STATE_WAIT_START; // 当前接收状态
uint8_t rxBuffer[PACKET_LENGTH];
uint8_t uartRxByte; // 单次中断接收到的字节

void SoftClock_Init(void);
void Process_Plate(uint8_t *inputPlate);
float Calculate_Fee(uint32_t durationSec);
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
void SoftClock_Init(void)
{
  sClock.hour = 8;
  sClock.minute = 0;
  sClock.second = 0;
  sClock.totalSec = 0; // 总秒数也从0开始
}

/**
 * @brief  计算停车费
 */
float Calculate_Fee(uint32_t durationSec)
{
  uint32_t mins = durationSec / 60;
  if (mins <= FREE_TIME_MIN)
    return 0.0;
  if (mins <= FIRST_STAGE_MAX)
    return FIRST_FEE;

  uint32_t extraMins = mins - FIRST_STAGE_MAX;
  float extraHours = ceil((float)extraMins / 60.0);
  return FIRST_FEE + (extraHours * ADDITIONAL_FEE);
}

/**
 * @brief  处理车牌逻辑
 */
void Process_Plate(uint8_t *inputPlate)
{
  // 1. 查找车牌
  for (int i = 0; i < carCount; i++)
  {
    if (memcmp(carList[i].plate, inputPlate, PLATE_LENGTH) == 0)
    {
      if (carList[i].isActive)
      {
        // --- 车辆出场 ---
        carList[i].isActive = 0;

        // 记录出场时间 (时分秒，用于显示)
        carList[i].leaveTime[0] = sClock.hour;
        carList[i].leaveTime[1] = sClock.minute;
        carList[i].leaveTime[2] = sClock.second;

        // 计算停车时长 (用 totalSec 相减，最准确)
        carList[i].durationSec = sClock.totalSec - carList[i].enterSec;
        carList[i].fee = Calculate_Fee(carList[i].durationSec);

        uint32_t dur = carList[i].durationSec;
        printf("\n========== 停车小票 ==========\n");
        printf("车牌: [%.7s]\n", inputPlate);
        printf("入场: %02d:%02d:%02d\n", carList[i].enterTime[0], carList[i].enterTime[1], carList[i].enterTime[2]);
        printf("出场: %02d:%02d:%02d\n", carList[i].leaveTime[0], carList[i].leaveTime[1], carList[i].leaveTime[2]);
        printf("时长: %02lu小时 %02lu分钟\n", dur / 3600, (dur % 3600) / 60);
        printf("费用: %.1f 元\n", carList[i].fee);
        printf("===============================\n\n");
      }
      else
      {
        // --- 再次入场 ---
        carList[i].enterSec = sClock.totalSec;
        carList[i].enterTime[0] = sClock.hour;
        carList[i].enterTime[1] = sClock.minute;
        carList[i].enterTime[2] = sClock.second;
        carList[i].isActive = 1;
        printf("车牌 [%.7s] 再次入场 | 时间: %02d:%02d:%02d\n", inputPlate, sClock.hour, sClock.minute, sClock.second);
      }
      return;
    }
  }

  // 2. 新车入场
  if (carCount < MAX_CARS)
  {
    memcpy(carList[carCount].plate, inputPlate, PLATE_LENGTH);
    carList[carCount].enterSec = sClock.totalSec;
    carList[carCount].enterTime[0] = sClock.hour;
    carList[carCount].enterTime[1] = sClock.minute;
    carList[carCount].enterTime[2] = sClock.second;
    carList[carCount].isActive = 1;

    printf("新车 [%.7s] 入场 | 时间: %02d:%02d:%02d\n", inputPlate, sClock.hour, sClock.minute, sClock.second);
    carCount++;
  }
}

int fputc(int ch, FILE *f)
{
  HAL_UART_Transmit(&huart2, (uint8_t *)&ch, 1, HAL_MAX_DELAY);
  return ch;
}

/* USER CODE END 0 */

/**
 * @brief  The application entry point.
 * @retval int
 */
int main(void)
{

  /* USER CODE BEGIN 1 */
  HAL_UART_Receive_IT(&huart3, rxBuffer, PACKET_LENGTH);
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
  MX_I2C1_Init();
  MX_USART3_UART_Init();
  MX_USART2_UART_Init();
  MX_TIM2_Init();
  /* USER CODE BEGIN 2 */

  HAL_TIM_Base_Start_IT(&htim2);
  OLED_Init();
  OLED_Clear();
  SoftClock_Init();
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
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
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.HSEPredivValue = RCC_HSE_PREDIV_DIV1;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLMUL = RCC_PLL_MUL9;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
   */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */

uint8_t Calculate_Checksum(uint8_t *data, uint16_t len)
{
  uint8_t sum = 0;
  for (int i = 0; i < len; i++)
  {
    sum += data[i];
  }
  return sum;
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
  if (huart->Instance == USART3)
  {
    // 1. 检查帧头是否正确
    if (rxBuffer[0] == FRAME_HEADER)
    {
      // 2. (可选) 检查校验和
      // 校验范围：帧头 + 数据
      uint8_t cal_sum = Calculate_Checksum(&rxBuffer[0], 8);

      if (cal_sum == rxBuffer[8])
      {
        // 3. 校验通过！提取中间的7个字节车牌数据去处理
        // &rxBuffer[1] 就是跳过第0位的帧头，指向后面的7个字节
        Process_Plate(&rxBuffer[1]);
      }
      else
      {
        printf("校验错误！\r\n");
      }
    }
    else
    {
      printf("帧头错误，丢弃数据！\r\n");
    }

    // 4. 无论数据是否有效，都要重新开启下一次接收
    HAL_UART_Receive_IT(&huart3, rxBuffer, PACKET_LENGTH);
  }
}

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
