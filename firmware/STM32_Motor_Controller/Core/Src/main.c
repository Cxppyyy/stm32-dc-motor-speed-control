/* USER CODE BEGIN Header */
/**
  * @file           : main.c
  * @brief          : Main program body
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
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
/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
TIM_HandleTypeDef htim2;
TIM_HandleTypeDef htim3;

UART_HandleTypeDef huart2;

/* USER CODE BEGIN PV */
typedef enum { STOPPED, OPEN_LOOP, CLOSED_LOOP, SWEEP } Mode;
static Mode mode = STOPPED;
static float rpm, target, duty, integral;
static uint16_t previous_count;
static uint32_t sample_time, report_time, sweep_time, no_motion_ms;
static unsigned sweep_index;
static char command[48];
static unsigned command_len;
static int discard_line;
/* Single producer (USART2 IRQ), single consumer (main loop). */
#define RX_SIZE 256U
static volatile uint8_t rx_buffer[RX_SIZE];
static volatile uint16_t rx_head, rx_tail;
static volatile uint8_t rx_fault;
static const float sweep_values[] = {0,25,50,75,100};
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_TIM2_Init(void);
static void MX_USART2_UART_Init(void);
static void MX_TIM3_Init(void);
/* USER CODE BEGIN PFP */
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
static float clamp(float x, float lo, float hi)
{
    return x < lo ? lo : (x > hi ? hi : x);
}
static void send(const char *s)
{
    HAL_UART_Transmit(&huart2, (uint8_t *)s, (uint16_t)strlen(s), 30);
}
static void set_pwm(float p)
{
    duty = clamp(p, 0, 100);
    __HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_2,
        (uint32_t)(duty * 10.0f + 0.5f));
}
static void stop_motor(void)
{
    mode = STOPPED; target = 0; integral = 0; no_motion_ms = 0;
    set_pwm(0);
}
static void status(void)
{
    char msg[128];
    const char *names[] = {"STOPPED", "PWM", "PI", "SWEEP"};
    unsigned r = (unsigned)(rpm * 10 + 0.5f);
    unsigned d = (unsigned)(duty * 10 + 0.5f);
    snprintf(msg, sizeof msg, "Mode: %s | Target: %u | RPM: %u.%u | PWM: %u.%u%%\r\n",
        names[mode], (unsigned)target, r/10, r%10, d/10, d%10);
    send(msg);
}
static void execute(char *s)
{
    for (char *p=s; *p; ++p) *p=(char)toupper((unsigned char)*p);
    if (!strcmp(s,"STOP")) { stop_motor(); send("Motor stopped\r\n"); }
    else if (!strcmp(s,"STATUS")) status();
    else if (!strcmp(s,"HELP")) send("STOP | PWM 0..100 | RPM 50..140 | SWEEP | STATUS | HELP\r\n");
    else if (!strcmp(s,"SWEEP")) {
        stop_motor(); mode=SWEEP; sweep_index=0; sweep_time=HAL_GetTick();
        send("Sweep started\r\n");
    } else if (!strncmp(s,"PWM ",4) || !strncmp(s,"RPM ",4)) {
        char *end; long v=strtol(s+4,&end,10);
        int closed = s[0]=='R';
        if (end==s+4 || *end || v<0 || v> (closed?140:100) || (closed && v<50)) {
            send("Invalid setpoint\r\n"); return;
        }
        if (closed && mode == CLOSED_LOOP) {
            /* Keep the integral and output; next control sample applies new target. */
            target=(float)v;
        } else {
            stop_motor();
            if (closed) { target=(float)v; mode=CLOSED_LOOP; }
            else if (v) { mode=OPEN_LOOP; set_pwm((float)v); }
        }
        status();
    } else send("Unknown command; type HELP\r\n");
}
/* Dedicated RX interrupt; TX remains blocking HAL UART transmit.
 * Do not define a second USART2_IRQHandler in stm32l4xx_it.c. */
void USART2_IRQHandler(void)
{
    uint32_t flags = USART2->ISR;
    if (flags & (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE | USART_ISR_PE)) {
        USART2->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NCF | USART_ICR_PECF;
        rx_fault = 1;
    }
    if (flags & UART_FLAG_RXNE) {
        uint8_t c = (uint8_t)USART2->RDR;
        uint16_t next = (uint16_t)((rx_head + 1U) % RX_SIZE);
        if (next == rx_tail) rx_fault = 1;
        else if (!rx_fault) { rx_buffer[rx_head] = c; rx_head = next; }
    }
}
static void poll_uart(void)
{
    uint8_t c;
    if (rx_fault) {
        __disable_irq();
        rx_tail = rx_head;
        rx_fault = 0;
        __enable_irq();
        stop_motor(); command_len=0; discard_line=1;
        send("UART receive fault: motor stopped; press Enter to resync\r\n");
    }
    /* Bounded polling keeps control updates responsive. */
    for (unsigned i=0;i<32;i++) {
        if (rx_fault || rx_tail == rx_head) break;
        c = rx_buffer[rx_tail];
        rx_tail = (uint16_t)((rx_tail + 1U) % RX_SIZE);
        if (c==27) { stop_motor(); command_len=0; discard_line=0; send("Motor stopped\r\n"); }
        else if (c=='\r' || c=='\n') {
            if (!discard_line && command_len) { command[command_len]=0; execute(command); }
            command_len=0; discard_line=0;
        } else if (!discard_line && (c==8 || c==127)) { if(command_len) --command_len; }
        else if (!discard_line && c>=32 && c<=126) {
            if (command_len<sizeof(command)-1) command[command_len++]=(char)c;
            else { discard_line=1; send("Command too long\r\n"); }
        }
    }
}
static void update_control(uint32_t now)
{
    uint32_t elapsed=now-sample_time;
    if (elapsed<100) return;
    uint16_t count=(uint16_t)__HAL_TIM_GET_COUNTER(&htim3);
    int16_t delta=(int16_t)(uint16_t)(count-previous_count);
    previous_count=count; sample_time=now;
    if (elapsed>500) { stop_motor(); rpm=0; send("Timing fault: stopped\r\n"); return; }
    rpm=(float)(delta<0?-(int32_t)delta:delta)*60000.0f/(700.0f*(float)elapsed);
    if (duty>=45 && delta==0) no_motion_ms+=elapsed; else no_motion_ms=0;
    if (no_motion_ms>=1500) { stop_motor(); send("No encoder motion: stopped\r\n"); return; }
    if (mode==CLOSED_LOOP) {
        float error=target-rpm;
        float proposed=integral+0.8f*error*((float)elapsed/1000.0f);
        float raw=0.4f*error+proposed;
        if ((raw>=0 && raw<=100) || (raw>100 && error<0) || (raw<0 && error>0))
            integral=clamp(proposed,0,100);
        set_pwm(0.4f*error+integral);
    } else if (mode==SWEEP && now-sweep_time>=5000) {
        sweep_time=now; ++sweep_index;
        if (sweep_index>=5) { stop_motor(); send("Sweep complete\r\n"); }
        else set_pwm(sweep_values[sweep_index]);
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
  MX_TIM2_Init();
  MX_USART2_UART_Init();
  MX_TIM3_Init();
  /* USER CODE BEGIN 2 */
  __HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_2, 0);
  if (HAL_TIM_PWM_Start(&htim2, TIM_CHANNEL_2) != HAL_OK) Error_Handler();
  if (HAL_TIM_Encoder_Start(&htim3, TIM_CHANNEL_ALL) != HAL_OK) Error_Handler();
  stop_motor();
  previous_count=(uint16_t)__HAL_TIM_GET_COUNTER(&htim3);
  sample_time=report_time=HAL_GetTick();
  HAL_NVIC_SetPriority(USART2_IRQn, 5, 0);
  HAL_NVIC_EnableIRQ(USART2_IRQn);
  __HAL_UART_ENABLE_IT(&huart2, UART_IT_RXNE);
  send("\r\nSTM32 PI Controller Initialized; motor stopped\r\nType HELP\r\n");
/* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */
    /* USER CODE BEGIN 3 */
    poll_uart();
    uint32_t now=HAL_GetTick();
    update_control(now);
    if (mode != STOPPED && command_len == 0 && !discard_line && rx_head == rx_tail && now-report_time>=2000) {
        report_time=now;
        status();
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

  /** Configure the main internal regulator output voltage
  */
  if (HAL_PWREx_ControlVoltageScaling(PWR_REGULATOR_VOLTAGE_SCALE1) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI;
  RCC_OscInitStruct.PLL.PLLM = 1;
  RCC_OscInitStruct.PLL.PLLN = 10;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV7;
  RCC_OscInitStruct.PLL.PLLQ = RCC_PLLQ_DIV2;
  RCC_OscInitStruct.PLL.PLLR = RCC_PLLR_DIV2;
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
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_4) != HAL_OK)
  {
    Error_Handler();
  }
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

  TIM_MasterConfigTypeDef sMasterConfig = {0};
  TIM_OC_InitTypeDef sConfigOC = {0};

  /* USER CODE BEGIN TIM2_Init 1 */
  /* USER CODE END TIM2_Init 1 */
  htim2.Instance = TIM2;
  htim2.Init.Prescaler = 79;
  htim2.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim2.Init.Period = 999;
  htim2.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim2.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_PWM_Init(&htim2) != HAL_OK)
  {
    Error_Handler();
  }
  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim2, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
  sConfigOC.OCMode = TIM_OCMODE_PWM1;
  sConfigOC.Pulse = 0;
  sConfigOC.OCPolarity = TIM_OCPOLARITY_HIGH;
  sConfigOC.OCFastMode = TIM_OCFAST_DISABLE;
  if (HAL_TIM_PWM_ConfigChannel(&htim2, &sConfigOC, TIM_CHANNEL_2) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN TIM2_Init 2 */
  /* USER CODE END TIM2_Init 2 */
  HAL_TIM_MspPostInit(&htim2);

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

  TIM_Encoder_InitTypeDef sConfig = {0};
  TIM_MasterConfigTypeDef sMasterConfig = {0};

  /* USER CODE BEGIN TIM3_Init 1 */

  /* USER CODE END TIM3_Init 1 */
  htim3.Instance = TIM3;
  htim3.Init.Prescaler = 0;
  htim3.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim3.Init.Period = 65535;
  htim3.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim3.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  sConfig.EncoderMode = TIM_ENCODERMODE_TI1;
  sConfig.IC1Polarity = TIM_ICPOLARITY_RISING;
  sConfig.IC1Selection = TIM_ICSELECTION_DIRECTTI;
  sConfig.IC1Prescaler = TIM_ICPSC_DIV1;
  sConfig.IC1Filter = 0;
  sConfig.IC2Polarity = TIM_ICPOLARITY_RISING;
  sConfig.IC2Selection = TIM_ICSELECTION_DIRECTTI;
  sConfig.IC2Prescaler = TIM_ICPSC_DIV1;
  sConfig.IC2Filter = 0;
  if (HAL_TIM_Encoder_Init(&htim3, &sConfig) != HAL_OK)
  {
    Error_Handler();
  }
  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim3, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN TIM3_Init 2 */

  /* USER CODE END TIM3_Init 2 */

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
  huart2.Init.OneBitSampling = UART_ONE_BIT_SAMPLE_DISABLE;
  huart2.AdvancedInit.AdvFeatureInit = UART_ADVFEATURE_NO_INIT;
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
  __HAL_RCC_GPIOH_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin : B1_Pin */
  GPIO_InitStruct.Pin = B1_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_FALLING;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(B1_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pin : LD2_Pin */
  GPIO_InitStruct.Pin = LD2_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(LD2_GPIO_Port, &GPIO_InitStruct);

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
  if (htim2.Instance == TIM2) __HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_2, 0);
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
