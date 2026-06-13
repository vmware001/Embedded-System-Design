#include <string>
#include <vector>
#include <cstring>

/* C headers for HAL and USB */
#include "main.h"
#include "usb_device.h"
#include "usbd_cdc_if.h"

#define MORSE_CODE_LONG 1
#define MORSE_CODE_SHORT 0
#define MORSE_CODE_SPEED_RATIO 2

/* Private variables */
static uint32_t s_lastHeartbeatTick = 0;
static uint32_t s_heartbeatCounter = 0;

/* Forward declarations */
static void MorseOutputString(const std::string& text);
static uint8_t USB_SendString(const char* text);

/* C-compatible interface forward declarations */
extern "C"
{
    void USBApp_ProcessCommand(char* cmdLine);
}

/**
 * @brief  USB CDC 字符串发送封装函数
 *         封装 CDC_Transmit_FS，支持忙状态重试与超时处理
 */
static uint8_t USB_SendString(const char* text) {
    uint16_t len = static_cast<uint16_t>(std::strlen(text));
    uint32_t startTick = HAL_GetTick();
    uint8_t result;

    if (len == 0) {
        return USBD_OK;
    }

    do {
        result = CDC_Transmit_FS(reinterpret_cast<uint8_t*>(const_cast<char*>(text)), len);
        if (result == USBD_OK) {
            return USBD_OK;
        }
        if ((HAL_GetTick() - startTick) > 500) {
            return result;
        }
        HAL_Delay(2);
    } while (result == USBD_BUSY);

    return result;
}

/**
 * @brief  去除字符串末尾的换行符（\r 和 \n）
 * @param  input 原始字符串
 * @return 去除尾部换行后的字符串
 */
static std::string StripNewline(const std::string& input) {
    std::string output = input;
    while (!output.empty() && (output.back() == '\r' || output.back() == '\n')) {
        output.pop_back();
    }
    return output;
}

/**
 * @brief  命令分发处理函数
 *         根据命令字符串匹配并执行对应的功能分支
 * @param  cmd 已去除换行符的命令字符串
 */
static void HandleCommand(const std::string& cmd) {
    char txBuf[160];

    if (cmd == "help") {
        USB_SendString("Commands: help, ping, status, dice, echo <text>, morse <text>\r\n");
    } else if (cmd == "ping") {
        USB_SendString("pong\r\n");
    } else if (cmd == "status") {
        int n = snprintf(txBuf, sizeof(txBuf),
            "Uptime: %lu ms, Heartbeat: %lu\r\n",
            HAL_GetTick(), s_heartbeatCounter);
        if (n > 0) {
            USB_SendString(txBuf);
        }
    } else if (cmd == "dice") {
        static uint32_t s_lcgSeed = HAL_GetTick();
        s_lcgSeed = s_lcgSeed * 1103515245UL + 12345UL;
        uint32_t diceValue = (s_lcgSeed % 6UL) + 1UL;
        int n = snprintf(txBuf, sizeof(txBuf), "Dice: %lu\r\n", diceValue);
        if (n > 0) {
            USB_SendString(txBuf);
        }
    } else if (cmd.length() >= 5 && cmd.substr(0, 5) == "echo ") {
        std::string echoText = cmd.substr(5);
        if (echoText.empty()) {
            USB_SendString("Usage: echo <text>\r\n");
        } else {
            int n = snprintf(txBuf, sizeof(txBuf), "Echo: %s\r\n", echoText.c_str());
            if (n > 0) {
                USB_SendString(txBuf);
            }
        }
    } else if (cmd.length() >= 6 && cmd.substr(0, 6) == "morse ") {
        std::string text = cmd.substr(6);
        if (text.empty()) {
            USB_SendString("Usage: morse <text>\r\n");
        } else {
            USB_SendString("Outputting Morse code...\r\n");
            MorseOutputString(text);
            USB_SendString("Done\r\n");
        }
    } else {
        int n = snprintf(txBuf, sizeof(txBuf), "Unknown command: %s\r\n", cmd.c_str());
        if (n > 0) {
            USB_SendString(txBuf);
        }
    }
}

static const char* g_morseTable[26] = {
    ".-", "-...", "-.-.", "-..", ".", "..-.", "--.", "....",
    "..", ".---", "-.-", ".-..", "--", "-.", "---", ".--.",
    "--.-", ".-.", "...", "-", "..-", "...-", ".--", "-..-",
    "-.--", "--.." };

static const char* g_morseNumTable[10] = {
    "-----", ".----", "..---", "...--", "....-",
    ".....", "-....", "--...", "---..", "----." };

static void MorseOutputSymbol(bool isShort) {
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_RESET);
    HAL_Delay(isShort ? 150 / MORSE_CODE_SPEED_RATIO : 450 / MORSE_CODE_SPEED_RATIO);
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_SET);
    HAL_Delay(150 / MORSE_CODE_SPEED_RATIO);
}

void MorseOutputLetter(char letter) {
    if (letter >= 'a' && letter <= 'z') {
        letter = letter - 'a' + 'A';
    }

    const char* pattern = nullptr;

    if (letter >= 'A' && letter <= 'Z') {
        pattern = g_morseTable[letter - 'A'];
    } else if (letter >= '0' && letter <= '9') {
        pattern = g_morseNumTable[letter - '0'];
    } else {
        return;
    }

    for (size_t i = 0; i < std::strlen(pattern); i++) {
        MorseOutputSymbol(pattern[i] == '.');
    }
    HAL_Delay(150 / MORSE_CODE_SPEED_RATIO);
}

void MorseOutputString(const std::string& text) {
    for (size_t i = 0; i < text.length(); i++) {
        if (text[i] == ' ') {
            HAL_Delay(1050 / MORSE_CODE_SPEED_RATIO);
        } else {
            MorseOutputLetter(text[i]);
        }
    }
}

/* C-compatible interface implementation */
extern "C"
{

    /**
     * @brief  USB 应用层初始化
     *         初始化心跳计时器基线
     */
    void USBApp_Init(void) {
        s_lastHeartbeatTick = HAL_GetTick();
    }

    /**
     * @brief  发送开机欢迎信息
     *         LED 闪烁提示后，通过 USB CDC 输出欢迎语
     */
    void USBApp_SendWelcome(void) {
        for (int i = 0; i < 5; i++) {
            HAL_GPIO_TogglePin(GPIOC, GPIO_PIN_13);
            HAL_Delay(200);
        }
        HAL_Delay(5000);//为USB枚举提供5s时间
        USB_SendString("\r\n===== STM32 USB CDC Demo =====\r\n");
        USB_SendString("Type 'help' and press Enter.\r\n");
    }

    /**
     * @brief  USB 应用主循环任务
     *         周期性心跳发送 + 接收标志轮询 + 命令触发
     */
    void USBApp_Run(void) {
        if ((HAL_GetTick() - s_lastHeartbeatTick) >= 1000) {
            char heartbeatMsg[64];
            s_lastHeartbeatTick = HAL_GetTick();
            s_heartbeatCounter++;

            if ((s_heartbeatCounter % 5UL) == 0UL) {
                int n = snprintf(heartbeatMsg, sizeof(heartbeatMsg),
                    "Heartbeat! %lu\r\n", s_heartbeatCounter);
                if (n > 0) {
                    USB_SendString(heartbeatMsg);
                }
            }
        }

        if (g_usbRxFlag != 0U) {
            uint32_t rxLen;
            char cmdBuf[APP_RX_DATA_SIZE + 1U];

            __disable_irq();
            rxLen = g_usbRxLength;
            if (rxLen > APP_RX_DATA_SIZE) {
                rxLen = APP_RX_DATA_SIZE;
            }
            std::memcpy(cmdBuf, g_usbRxBuffer, rxLen);
            g_usbRxFlag = 0U;
            g_usbRxLength = 0U;
            __enable_irq();

            cmdBuf[rxLen] = '\0';
            USBApp_ProcessCommand(cmdBuf);
        }
    }

    /**
     * @brief  USB 命令处理入口
     *         将 C 字符串转为 std::string 后进入 C++ 命令解析流程
     * @param  cmdLine 从 USB 接收回调传入的原始命令行缓冲区
     */
    void USBApp_ProcessCommand(char* cmdLine) {
        std::string cmd = StripNewline(std::string(cmdLine));
        if (cmd.empty()) {
            return;
        }
        HandleCommand(cmd);
    }

} /* extern "C" */
