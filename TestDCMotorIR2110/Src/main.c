/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2025 STMicroelectronics.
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
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdbool.h>
#include <ctype.h>
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */
#define IDLE   0
#define DONE   1
#define F_CLK  72000000UL

volatile uint8_t gu8_State = IDLE;

volatile uint32_t gu32_T1 = 0;
volatile uint32_t gu32_T2 = 0;
volatile uint32_t gu32_Ticks = 0;
volatile uint16_t gu16_TIM2_OVC = 0;
volatile uint32_t gu32_Freq = 0;

volatile bool tx_complete = false;
volatile bool rx_complete = false;

#define RX_BUFFER_SIZE 100
#define ECHO_BUFFER_SIZE 128U
#define CONTROL_PERIOD_MS 10U
#define SPEED_PID_PERIOD_MS 20U

uint8_t rx_buffer[RX_BUFFER_SIZE];
volatile uint8_t rx_index = 0;
uint8_t rx_data;
uint8_t echo_buffer[ECHO_BUFFER_SIZE];
volatile uint8_t echo_head = 0;
volatile uint8_t echo_tail = 0;
volatile bool echo_overflow = false;
volatile bool echo_tx_error = false;

float current_duty = 0.0f;        // Duty hiện tại (%)
float current_freq = 10000.0f;    // Tần số PWM mặc định 10kHz
uint32_t current_period = 999;
uint32_t current_psc = 0;

/* Proteus/PC interface */
float speed_setpoint_rpm = 0.0f;
float speed_feedback_rpm = 0.0f;
float current_setpoint_a = 0.0f;
float current_feedback_a = 0.0f;

/* PLACEHOLDER: update these values for the real encoder/current sensor. */
#ifndef ENCODER_PULSES_PER_REV
#define ENCODER_PULSES_PER_REV 1.0f
#endif
#ifndef ADC_VREF_MV
#define ADC_VREF_MV 3300.0f
#endif
#ifndef ADC_MAX
#define ADC_MAX 4095.0f
#endif
#ifndef CURRENT_SENSOR_OFFSET_MV
#define CURRENT_SENSOR_OFFSET_MV 1650.0f
#endif
#ifndef CURRENT_SENSOR_SCALE_MV_PER_A
#define CURRENT_SENSOR_SCALE_MV_PER_A 100.0f
#endif

/* PLACEHOLDER PID gains: tune from PC or replace these values later. */
typedef struct {
    float kp;
    float ki;
    float kd;
    float integral;
    float previous_error;
    float output_min;
    float output_max;
} PID_t;

PID_t speed_pid = {
    .kp = 0.10f,
    .ki = 0.01f,
    .kd = 0.00f,
    .integral = 0.0f,
    .previous_error = 0.0f,
    .output_min = 0.0f,
    .output_max = 5.0f
};

PID_t current_pid = {
    .kp = 20.0f,
    .ki = 2.0f,
    .kd = 0.00f,
    .integral = 0.0f,
    .previous_error = 0.0f,
    .output_min = 0.0f,
    .output_max = 95.0f
};

uint32_t adc_raw_current = 0;
bool telemetry_enabled = false;

typedef enum {
    DIR_STOP,
    DIR_FORWARD,
    DIR_REVERSE
} MotorDir_t;

MotorDir_t motor_dir = DIR_STOP;

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
TIM_HandleTypeDef htim1;
TIM_HandleTypeDef htim2;

UART_HandleTypeDef huart2;

/* USER CODE BEGIN PV */

int __io_putchar(int ch)
{
    HAL_UART_Transmit(&huart2, (uint8_t *)&ch, 1, HAL_MAX_DELAY);
    return ch;
}

static void UART_Queue_Echo(uint8_t ch)
{
    uint8_t next = (uint8_t)((echo_head + 1U) % ECHO_BUFFER_SIZE);
    if (next == echo_tail)
    {
        echo_overflow = true;
        return;
    }

    echo_buffer[echo_head] = ch;
    echo_head = next;
}

static void UART_Process_Echo(void)
{
    while (echo_tail != echo_head)
    {
        uint8_t ch = echo_buffer[echo_tail];
        if (HAL_UART_Transmit(&huart2, &ch, 1, HAL_MAX_DELAY) != HAL_OK)
        {
            echo_tx_error = true;
            echo_tail = echo_head;
            break;
        }

        echo_tail = (uint8_t)((echo_tail + 1U) % ECHO_BUFFER_SIZE);
    }

    if (echo_overflow || echo_tx_error)
    {
        echo_overflow = false;
        echo_tx_error = false;
        printf("\r\nUART echo error\r\n");
    }
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART2) {
        uint8_t received_char = rx_buffer[rx_index];

        if (received_char == '\b' || received_char == 0x7F)
        {
            if (rx_index > 0)
            {
                rx_index--;
                UART_Queue_Echo('\b');
                UART_Queue_Echo(' ');
                UART_Queue_Echo('\b');
            }
        }
        else if (received_char == '\n' || received_char == '\r')
        {
            UART_Queue_Echo('\r');
            UART_Queue_Echo('\n');
            rx_complete = 1;
        }
        else
        {
            UART_Queue_Echo(received_char);
            rx_index++;
            if (rx_index >= RX_BUFFER_SIZE - 1U)
            {
                rx_complete = 1;
            }
        }

        if (!rx_complete)
        {
            HAL_UART_Receive_IT(&huart2, &rx_buffer[rx_index], 1);
        }
    }
}


void HAL_TIM_IC_CaptureCallback(TIM_HandleTypeDef* htim)
{
    if(gu8_State == IDLE)
    {
        gu32_T1 = TIM2->CCR1;
        gu16_TIM2_OVC = 0;
        gu8_State = DONE;
    }
    else if(gu8_State == DONE)
    {
        gu32_T2 = TIM2->CCR1;
        gu32_Ticks = (gu32_T2 + (gu16_TIM2_OVC * 65536)) - gu32_T1;

        gu8_State = IDLE;
    }
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef* htim)
{
    if(htim ->Instance == TIM2)
    	gu16_TIM2_OVC++;
}

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_TIM2_Init(void);
static void MX_TIM1_Init(void);
static void MX_ADC1_Init(void);
static void MX_USART2_UART_Init(void);
/* USER CODE BEGIN PFP */

void Motor_Control(MotorDir_t dir, float duty);
void Set_PWM_Frequency(float freq_hz);
void UART_Process_Command(void);
float PID_Update(PID_t *pid, float setpoint, float feedback, float dt);
void Control_Update(void);
float Read_Current_Feedback_A(void);
float Read_Speed_Feedback_RPM(void);
void Print_Telemetry(void);

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
void Set_PWM_DutyCycle(float fDuty);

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
  MX_TIM2_Init();
  MX_TIM1_Init();
  MX_ADC1_Init();
  MX_USART2_UART_Init();
  /* USER CODE BEGIN 2 */

  HAL_TIM_Base_Start_IT(&htim2);
  HAL_TIM_IC_Start_IT(&htim2, TIM_CHANNEL_1);
  HAL_TIM_PWM_Start(&htim1, TIM_CHANNEL_1);

  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  // Enable driver (SD = HIGH)
  //   HAL_GPIO_WritePin(GPIOA, GPIO_PIN_2, GPIO_PIN_SET);



  // Khởi động PWM
  Set_PWM_Frequency(current_freq);
  HAL_TIM_PWM_Start(&htim1, TIM_CHANNEL_1);
  HAL_TIM_PWM_Start(&htim1, TIM_CHANNEL_2);

  printf("Motor Control Ready. Freq: %.0f Hz\r\n", current_freq);
  printf("FREQ:10000          -> PWM = 10kHz \r\n");
  printf("FWD:75.5            -> Forward: duty = 75.5 percent \r\n");
  printf("REV:30.0            -> Reverse: duty = 30.0 percent\r\n");
  printf("BRAKE               -> \r\n");
  printf("COAST               -> free stop \r\n");
  printf("STOP                -> (coast + PWM off)\r\n");
  printf("SET_SPEED:<integer rpm> -> speed setpoint\r\n");
  printf("GET                 -> print telemetry\r\n");
  printf("TELEMETRY_ON        -> print every 500 ms while idle\r\n");
  printf("TELEMETRY_OFF       -> stop periodic telemetry\r\n");
  printf("PID_SPEED:kp,ki,kd  -> tune outer loop\r\n");
  printf("PID_CURRENT:kp,ki,kd -> tune inner loop\r\n");
  printf("COMMAND: \r\n");

  // Bắt đầu nhận UART ngắt

  HAL_UART_Receive_IT(&huart2, &rx_buffer[rx_index], 1);


  while (1)
  {
    static uint32_t last_control_tick = 0;
    static uint32_t last_speed_pid_tick = 0;
    static uint32_t last_telemetry_tick = 0;
    uint32_t now = HAL_GetTick();
    UART_Process_Echo();

    if (now - last_control_tick >= CONTROL_PERIOD_MS)
    {
      last_control_tick = now;
      if (now - last_speed_pid_tick >= SPEED_PID_PERIOD_MS)
      {
        last_speed_pid_tick = now;
        Control_Update();
      }
      else
      {
        /* Inner current loop is updated by the remaining 10 ms calls. */
        current_feedback_a = Read_Current_Feedback_A();
        float duty = PID_Update(&current_pid, current_setpoint_a,
                                current_feedback_a, CONTROL_PERIOD_MS / 1000.0f);

        if (speed_setpoint_rpm > 0.0f)
          Motor_Control(DIR_FORWARD, duty);
        else if (speed_setpoint_rpm < 0.0f)
          Motor_Control(DIR_REVERSE, duty);
        else
          Motor_Control(DIR_STOP, 0.0f);
      }
    }

    if (telemetry_enabled && rx_index == 0U && !rx_complete &&
        echo_tail == echo_head && now - last_telemetry_tick >= 500U)
    {
      last_telemetry_tick = now;
      Print_Telemetry();
    }
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
	// HAL_GPIO_TogglePin(GPIOC, GPIO_PIN_13);
	// HAL_Delay(1000);

     // Xử lý lệnh UART khi nhận được '\n'
	 if(rx_complete == 1 && echo_tail == echo_head)
	 	{
	 		// Null-terminate the string
	 		rx_buffer[rx_index] = '\0';

	 		// Process the received string (e.g., echo back)
// 			printf("%s\r\n",rx_buffer);

       		UART_Process_Command();
       		rx_complete = 0;
	 		rx_index = 0;
            last_telemetry_tick = HAL_GetTick();
	 		// Re-enable interrupt for next character
	 		HAL_UART_Receive_IT(&huart2, &rx_buffer[rx_index], 1);
	 	//	printf("Command: ");
	 	}

     if(gu32_Ticks != 0){

       //   float fTest = (float)F_CLK/(float)gu32_Ticks;
       //   printf("Frequency = %f Hz\n\r", fTest);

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
  * @brief ADC1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_ADC1_Init(void)
{
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_ADC1_CLK_ENABLE();

  RCC->CFGR &= ~RCC_CFGR_ADCPRE;
  RCC->CFGR |= RCC_CFGR_ADCPRE_DIV6;

  GPIO_InitTypeDef gpio = {0};
  gpio.Pin = GPIO_PIN_1;
  gpio.Mode = GPIO_MODE_ANALOG;
  HAL_GPIO_Init(GPIOA, &gpio);

  ADC1->CR1 = 0;
  ADC1->CR2 = ADC_CR2_EXTSEL;
  ADC1->SMPR2 = (7U << 3); /* Channel 1: 239.5 ADC cycles */
  ADC1->SQR1 = 0;
  ADC1->SQR3 = 1U;

  ADC1->CR2 |= ADC_CR2_ADON;
  HAL_Delay(1);
  ADC1->CR2 |= ADC_CR2_CAL;
  while (ADC1->CR2 & ADC_CR2_CAL);
}

/**
  * @brief TIM1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_TIM1_Init(void)
{

  /* USER CODE BEGIN TIM1_Init 0 */

  /* USER CODE END TIM1_Init 0 */

  TIM_ClockConfigTypeDef sClockSourceConfig = {0};
  TIM_MasterConfigTypeDef sMasterConfig = {0};
  TIM_OC_InitTypeDef sConfigOC = {0};
  TIM_BreakDeadTimeConfigTypeDef sBreakDeadTimeConfig = {0};

  /* USER CODE BEGIN TIM1_Init 1 */

  /* USER CODE END TIM1_Init 1 */
  htim1.Instance = TIM1;
  htim1.Init.Prescaler = 1;
  htim1.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim1.Init.Period = 100;
  htim1.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim1.Init.RepetitionCounter = 0;
  htim1.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;
  if (HAL_TIM_Base_Init(&htim1) != HAL_OK)
  {
    Error_Handler();
  }
  sClockSourceConfig.ClockSource = TIM_CLOCKSOURCE_INTERNAL;
  if (HAL_TIM_ConfigClockSource(&htim1, &sClockSourceConfig) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_TIM_PWM_Init(&htim1) != HAL_OK)
  {
    Error_Handler();
  }
  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim1, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
  sConfigOC.OCMode = TIM_OCMODE_PWM1;
  sConfigOC.Pulse = 0;
  sConfigOC.OCPolarity = TIM_OCPOLARITY_HIGH;
  sConfigOC.OCNPolarity = TIM_OCNPOLARITY_HIGH;
  sConfigOC.OCFastMode = TIM_OCFAST_DISABLE;
  sConfigOC.OCIdleState = TIM_OCIDLESTATE_RESET;
  sConfigOC.OCNIdleState = TIM_OCNIDLESTATE_RESET;
  if (HAL_TIM_PWM_ConfigChannel(&htim1, &sConfigOC, TIM_CHANNEL_1) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_TIM_PWM_ConfigChannel(&htim1, &sConfigOC, TIM_CHANNEL_2) != HAL_OK)
  {
    Error_Handler();
  }
  sBreakDeadTimeConfig.OffStateRunMode = TIM_OSSR_DISABLE;
  sBreakDeadTimeConfig.OffStateIDLEMode = TIM_OSSI_DISABLE;
  sBreakDeadTimeConfig.LockLevel = TIM_LOCKLEVEL_OFF;
  sBreakDeadTimeConfig.DeadTime = 72;
  sBreakDeadTimeConfig.BreakState = TIM_BREAK_ENABLE;
  sBreakDeadTimeConfig.BreakPolarity = TIM_BREAKPOLARITY_HIGH;
  sBreakDeadTimeConfig.AutomaticOutput = TIM_AUTOMATICOUTPUT_DISABLE;
  if (HAL_TIMEx_ConfigBreakDeadTime(&htim1, &sBreakDeadTimeConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN TIM1_Init 2 */

  // Start PWM với complementary
    HAL_TIM_PWM_Start(&htim1, TIM_CHANNEL_1);
    HAL_TIMEx_PWMN_Start(&htim1, TIM_CHANNEL_1);

    HAL_TIM_PWM_Start(&htim1, TIM_CHANNEL_2);
    HAL_TIMEx_PWMN_Start(&htim1, TIM_CHANNEL_2);

  /* USER CODE END TIM1_Init 2 */
  HAL_TIM_MspPostInit(&htim1);

}

/**
  * @brief TIM2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_TIM2_Init(void)
{

  /* USER CODE BEGIN TIM2_Init 0 */

  /* USER CODE END TIM2_Init 0 */

  TIM_ClockConfigTypeDef sClockSourceConfig = {0};
  TIM_MasterConfigTypeDef sMasterConfig = {0};
  TIM_IC_InitTypeDef sConfigIC = {0};

  /* USER CODE BEGIN TIM2_Init 1 */

  /* USER CODE END TIM2_Init 1 */
  htim2.Instance = TIM2;
  htim2.Init.Prescaler = 0;
  htim2.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim2.Init.Period = 65535;
  htim2.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim2.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;
  if (HAL_TIM_Base_Init(&htim2) != HAL_OK)
  {
    Error_Handler();
  }
  sClockSourceConfig.ClockSource = TIM_CLOCKSOURCE_INTERNAL;
  if (HAL_TIM_ConfigClockSource(&htim2, &sClockSourceConfig) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_TIM_IC_Init(&htim2) != HAL_OK)
  {
    Error_Handler();
  }
  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim2, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
  sConfigIC.ICPolarity = TIM_INPUTCHANNELPOLARITY_RISING;
  sConfigIC.ICSelection = TIM_ICSELECTION_DIRECTTI;
  sConfigIC.ICPrescaler = TIM_ICPSC_DIV1;
  sConfigIC.ICFilter = 0;
  if (HAL_TIM_IC_ConfigChannel(&htim2, &sConfigIC, TIM_CHANNEL_1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN TIM2_Init 2 */

  /* USER CODE END TIM2_Init 2 */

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
  HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_RESET);

  /*Configure GPIO pin : PC13 */
  GPIO_InitStruct.Pin = GPIO_PIN_13;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */

void UART_Process_Command(void)
{
  for (int i = 0; rx_buffer[i] != '\0'; i++)
  {
    rx_buffer[i] = (uint8_t)toupper((unsigned char)rx_buffer[i]);
  }

  char *token = strtok((char *)rx_buffer, ":=");
  if (token == NULL) {
	  printf("--Wrong input---\r\n");
	  return;
  }

  if (strcmp(token, "FREQ") == 0)
  {
    char *val = strtok(NULL, ":");
    if (val)
    {
      //float freq = atof(val);
      int freq = atoi(val);

      if (freq >= 100 && freq <= 50000) // Giới hạn an toàn cho STM32F103 @72MHz
      {
        Set_PWM_Frequency(freq);
        current_freq = freq;
        printf("PWM Frequency set to %d Hz\r\n", freq);
      }
      else
      {
        printf("Error: Frequency out of range (100-50000 Hz)\r\n");
      }
    }
  }
  else if (strcmp(token, "FWD") == 0)
  {
    char *val = strtok(NULL, ":");
    if (val)
    {
      int duty = atoi(val);
      if (duty >= 0 && duty <= 95)
      {
        Motor_Control(DIR_FORWARD, duty);
        printf("Forward %d \r\n", duty);
      }
    }
  }
  else if (strcmp(token, "REV") == 0)
  {
    char *val = strtok(NULL, ":");
    if (val)
    {
      int duty = atoi(val);
      if (duty >= 0 && duty <= 95)
      {
        Motor_Control(DIR_REVERSE, duty);
        printf("Reverse %d \r\n", duty);
      }
    }
  }
  else if (strcmp(token, "BRAKE") == 0)
  {
    Motor_Control(DIR_STOP, 100); // Brake = low-side ON
    printf("Brake\r\n");
  }
  else if (strcmp(token, "COAST") == 0 || strcmp(token, "STOP") == 0)
  {
    Motor_Control(DIR_STOP, 0);
    printf("Coast/Stop\r\n");
  }
  else if (strcmp(token, "SET_SPEED") == 0)
  {
    char *val = strtok(NULL, ":=");
    if (val)
    {
      char *endptr = NULL;
      long rpm_value = strtol(val, &endptr, 10);
      bool has_digits = endptr != val;
      while (isspace((unsigned char)*endptr))
      {
        endptr++;
      }

      if (!has_digits || *endptr != '\0')
      {
        printf("Error: invalid speed value\r\n");
      }
      else if (rpm_value >= -5000L && rpm_value <= 5000L)
      {
        float rpm = (float)rpm_value;
        speed_setpoint_rpm = rpm;
        if (rpm == 0.0f)
        {
          speed_pid.integral = 0.0f;
          current_setpoint_a = 0.0f;
          Motor_Control(DIR_STOP, 0.0f);
        }
        printf("Speed setpoint: %ld rpm\r\n", rpm_value);
      }
      else
      {
        printf("Error: speed out of range (-5000 to 5000 rpm)\r\n");
      }
    }
  }
  else if (strcmp(token, "GET") == 0)
  {
    Print_Telemetry();
  }
  else if (strcmp(token, "TELEMETRY_ON") == 0)
  {
    telemetry_enabled = true;
    printf("Telemetry ON\r\n");
  }
  else if (strcmp(token, "TELEMETRY_OFF") == 0)
  {
    telemetry_enabled = false;
    printf("Telemetry OFF\r\n");
  }
  else if (strcmp(token, "PID_SPEED") == 0)
  {
    char *kp = strtok(NULL, ",");
    char *ki = strtok(NULL, ",");
    char *kd = strtok(NULL, ",");
    if (kp && ki && kd)
    {
      speed_pid.kp = strtof(kp, NULL);
      speed_pid.ki = strtof(ki, NULL);
      speed_pid.kd = strtof(kd, NULL);
      speed_pid.integral = 0.0f;
      printf("Speed PID: kp=%.6f ki=%.6f kd=%.6f\r\n",
             speed_pid.kp, speed_pid.ki, speed_pid.kd);
    }
  }
  else if (strcmp(token, "PID_CURRENT") == 0)
  {
    char *kp = strtok(NULL, ",");
    char *ki = strtok(NULL, ",");
    char *kd = strtok(NULL, ",");
    if (kp && ki && kd)
    {
      current_pid.kp = strtof(kp, NULL);
      current_pid.ki = strtof(ki, NULL);
      current_pid.kd = strtof(kd, NULL);
      current_pid.integral = 0.0f;
      printf("Current PID: kp=%.6f ki=%.6f kd=%.6f\r\n",
             current_pid.kp, current_pid.ki, current_pid.kd);
    }
  }
  else {
	  printf("--Wrong input---\r\n");
  }
}

void Set_PWM_Frequency(float freq_hz)
{
  uint32_t tim_clk = HAL_RCC_GetPCLK2Freq() * 2; // APB2 = 72MHz nếu không chia
  uint32_t psc = 0;
  uint32_t period;

  // Tìm PSC và ARR phù hợp
  do {
    period = (uint32_t)(tim_clk / (freq_hz * (psc + 1))) - 1;
    if (period > 65535) psc++;
  } while (period > 65535 && psc < 65535);

  if (period > 65535) period = 65535;

  __HAL_TIM_SET_PRESCALER(&htim1, psc);
  __HAL_TIM_SET_AUTORELOAD(&htim1, period);

  current_period = period;
  current_psc = psc;

  printf("Current period: %ld, Current prescal: %ld \r\n", period,psc);
}

float PID_Update(PID_t *pid, float setpoint, float feedback, float dt)
{
  float error = setpoint - feedback;
  pid->integral += error * dt;

  if (pid->integral > pid->output_max)
    pid->integral = pid->output_max;
  if (pid->integral < pid->output_min)
    pid->integral = pid->output_min;

  float derivative = (dt > 0.0f) ? (error - pid->previous_error) / dt : 0.0f;
  float output = pid->kp * error
               + pid->ki * pid->integral
               + pid->kd * derivative;

  pid->previous_error = error;

  if (output > pid->output_max)
    output = pid->output_max;
  if (output < pid->output_min)
    output = pid->output_min;

  return output;
}

float Read_Current_Feedback_A(void)
{
  ADC1->SR &= ~ADC_SR_EOC;
  ADC1->CR2 |= ADC_CR2_EXTTRIG | ADC_CR2_SWSTART;
  while (!(ADC1->SR & ADC_SR_EOC));
  adc_raw_current = (uint32_t)ADC1->DR & 0x0FFFU;

  float voltage_mv = (adc_raw_current * ADC_VREF_MV) / ADC_MAX;
  float current_a = (voltage_mv - CURRENT_SENSOR_OFFSET_MV)
                    / CURRENT_SENSOR_SCALE_MV_PER_A;
  if (current_a < 0.0f)
    current_a = 0.0f;
  return current_a;
}

float Read_Speed_Feedback_RPM(void)
{
  if (gu32_Ticks == 0)
    return speed_feedback_rpm;

  float frequency_hz = (float)F_CLK / (float)gu32_Ticks;
  gu32_Ticks = 0;
  return frequency_hz * 60.0f / ENCODER_PULSES_PER_REV;
}

void Control_Update(void)
{
  speed_feedback_rpm = Read_Speed_Feedback_RPM();

  if (speed_setpoint_rpm == 0.0f)
  {
    speed_pid.integral = 0.0f;
    speed_pid.previous_error = 0.0f;
    current_setpoint_a = 0.0f;
  }
  else
  {
    float signed_setpoint = (speed_setpoint_rpm < 0.0f)
                          ? -speed_setpoint_rpm : speed_setpoint_rpm;
    float signed_feedback = (speed_setpoint_rpm < 0.0f)
                          ? -speed_feedback_rpm : speed_feedback_rpm;
    current_setpoint_a = PID_Update(&speed_pid, signed_setpoint,
                                    signed_feedback, SPEED_PID_PERIOD_MS / 1000.0f);
  }

  current_feedback_a = Read_Current_Feedback_A();
  float duty = PID_Update(&current_pid, current_setpoint_a,
                          current_feedback_a, CONTROL_PERIOD_MS / 1000.0f);

  if (speed_setpoint_rpm > 0.0f)
    Motor_Control(DIR_FORWARD, duty);
  else if (speed_setpoint_rpm < 0.0f)
    Motor_Control(DIR_REVERSE, duty);
  else
    Motor_Control(DIR_STOP, 0.0f);
}

void Print_Telemetry(void)
{
  printf("SPEED_SET=%.1f,SPEED_FB=%.1f,CURRENT_SET=%.3f,"
         "CURRENT_FB=%.3f,DUTY=%.1f,ADC=%lu\r\n",
         speed_setpoint_rpm,
         speed_feedback_rpm,
         current_setpoint_a,
         current_feedback_a,
         current_duty,
         (unsigned long)adc_raw_current);
}

void Motor_Control(MotorDir_t dir, float duty_percent)
{
  current_duty = duty_percent;
  motor_dir = dir;

  uint32_t pulse = (uint32_t)((duty_percent / 100.0f) * (htim1.Instance->ARR + 1));

  switch (dir)
  {
    case DIR_FORWARD:
      // Bên trái: high-side PWM, low-side complementary → tự dead-time
      // Bên phải: low-side ON (high-side OFF)
      __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_1, pulse);   // HIN1 PWM
      __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_2, 0);       // HIN2 = 0 → LIN2 = FULL ON (do complementary)
      break;

    case DIR_REVERSE:
      // Bên phải PWM high-side, bên trái low-side ON
      __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_1, 0);       // HIN1 = 0 → LIN1 FULL ON
      __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_2, pulse);   // HIN2 PWM
      break;

    case DIR_STOP:
      if (duty_percent > 50.0f) // Brake: cả hai low-side ON
      {
        __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_1, 0);
        __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_2, 0);
      }
      else // Coast: tất cả OFF
      {
        __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_1, 0);
        __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_2, 0);
        // Hoặc set pulse = ARR+1 để chắc chắn OFF (tùy polarity)
      }
      break;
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
     tex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
