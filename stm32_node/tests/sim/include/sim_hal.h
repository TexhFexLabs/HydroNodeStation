/* Host stand-in for the STM32 HAL pieces the simulated firmware touches.
 * Only what the compiled sources need; behaviour lives in ../sim_hw.c. */
#ifndef SIM_HAL_H
#define SIM_HAL_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#define __IO volatile
typedef enum { HAL_OK = 0, HAL_ERROR, HAL_BUSY, HAL_TIMEOUT } HAL_StatusTypeDef;

uint32_t __get_PRIMASK(void);
void __disable_irq(void);
void __enable_irq(void);
void __set_PRIMASK(uint32_t primask);

typedef struct { uint32_t ErrorCode; } I2C_HandleTypeDef;
extern I2C_HandleTypeDef hi2c2;
uint32_t HAL_I2C_GetError(I2C_HandleTypeDef *h);

typedef struct { void *Instance; struct { uint32_t ClockErrorDetection; } Init; } RNG_HandleTypeDef;
extern RNG_HandleTypeDef hrng;
#define RNG ((void *)0x50010000UL)
#define RNG_CED_ENABLE 0U
HAL_StatusTypeDef HAL_RNG_Init(RNG_HandleTypeDef *h);
HAL_StatusTypeDef HAL_RNG_GenerateRandomNumber(RNG_HandleTypeDef *h, uint32_t *value);
HAL_StatusTypeDef HAL_RNG_DeInit(RNG_HandleTypeDef *h);

typedef struct { int unused; } RTC_HandleTypeDef;
extern RTC_HandleTypeDef hrtc;
#define RTC_BKP_DR0 0U
#define RTC_BKP_DR1 1U
#define RTC_BKP_DR2 2U
#define RTC_BKP_DR3 3U
#define RTC_BKP_DR4 4U
#define RTC_BKP_DR5 5U
#define RTC_BKP_DR6 6U
#define RTC_BKP_DR7 7U
#define RTC_BKP_DR8 8U
#define RTC_BKP_DR9 9U
uint32_t HAL_RTCEx_BKUPRead(RTC_HandleTypeDef *h, uint32_t reg);
void HAL_RTCEx_BKUPWrite(RTC_HandleTypeDef *h, uint32_t reg, uint32_t value);

typedef struct { volatile uint32_t CSR; } RCC_TypeDef;
typedef struct { volatile uint32_t KR, PR, RLR, SR; } IWDG_TypeDef;
extern RCC_TypeDef sim_rcc;
extern IWDG_TypeDef sim_iwdg;
#define RCC (&sim_rcc)
#define IWDG (&sim_iwdg)
void sim_clear_reset_flags(void);
#define __HAL_RCC_CLEAR_RESET_FLAGS() sim_clear_reset_flags()
#define __HAL_RCC_RTCAPB_CLK_ENABLE() do { } while (0)
#define __HAL_RCC_GPIOA_CLK_ENABLE() do { } while (0)
#define __HAL_RCC_GPIOB_CLK_ENABLE() do { } while (0)
void HAL_PWR_EnableBkUpAccess(void);

typedef struct { uint32_t Pin, Mode, Pull, Speed; } GPIO_InitTypeDef;
#define GPIOA ((void *)1)
#define GPIOB ((void *)2)
#define GPIO_PIN_RESET 0
#define GPIO_PIN_SET 1
#define GPIO_MODE_OUTPUT_PP 1U
#define GPIO_MODE_IT_FALLING 2U
#define GPIO_NOPULL 0U
#define GPIO_SPEED_FREQ_LOW 0U
#define LED_DIAG_GPIO_Port GPIOB
#define LED_DIAG_Pin (1U << 3)
#define CNT1_Pin (1U << 4)
#define CNT2_Pin (1U << 5)
#define EXTI4_IRQn 10
#define EXTI9_5_IRQn 23
void HAL_GPIO_Init(void *port, GPIO_InitTypeDef *init);
void HAL_GPIO_WritePin(void *port, uint32_t pin, int state);
void HAL_NVIC_SetPriority(int irq, uint32_t pre, uint32_t sub);
void HAL_NVIC_EnableIRQ(int irq);
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin);

void NVIC_SystemReset(void) __attribute__((noreturn));
void HAL_NVIC_SystemReset(void) __attribute__((noreturn));
void HAL_Delay(uint32_t ms);
uint32_t HAL_GetTick(void);
void Error_Handler(void);
uint8_t SystemClock_LseAttempts(void);
#define BOARD_HW_REV 2U

/* Standby (Core/Src/standby.c is compiled unchanged against these). */
typedef struct { volatile uint32_t OPTR; } FLASH_TypeDef;
extern FLASH_TypeDef sim_flash_regs;
#define FLASH (&sim_flash_regs)
#define FLASH_OPTR_IWDG_STDBY (1UL << 19)
typedef struct { volatile uint32_t SSR; } RTC_TypeDef;
RTC_TypeDef *sim_rtc_regs(void);
#define RTC (sim_rtc_regs())
#define RTC_N_PREDIV_S 10
#define RTC_ALARM_A 0x100U
#define RTC_ALARMSUBSECONDBIN_AUTOCLR_NO 0U
#define RTC_ALARMMASK_NONE 0U
#define RTC_ALARMSUBSECONDBINMASK_NONE 0U
#define RTC_FORMAT_BCD 1U
typedef struct { uint32_t BinaryAutoClr; struct { uint32_t SubSeconds; } AlarmTime; uint32_t AlarmMask;
                 uint32_t AlarmSubSecondMask; uint32_t Alarm; } RTC_AlarmTypeDef;
HAL_StatusTypeDef HAL_RTC_DeactivateAlarm(RTC_HandleTypeDef *h, uint32_t alarm);
HAL_StatusTypeDef HAL_RTC_SetAlarm_IT(RTC_HandleTypeDef *h, RTC_AlarmTypeDef *a, uint32_t format);
void MX_RTC_Init(void);
#define PWR_FLAG_SB 1U
#define PWR_FLAG_WU 2U
int sim_pwr_flag(uint32_t flag);
void sim_pwr_clear(uint32_t flag);
#define __HAL_PWR_GET_FLAG(f) sim_pwr_flag(f)
#define __HAL_PWR_CLEAR_FLAG(f) sim_pwr_clear(f)
void HAL_PWREx_EnableInternalWakeUpLine(void);
void HAL_PWR_EnterSTANDBYMode(void) __attribute__((noreturn));
#endif
