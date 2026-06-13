#ifndef __FUNC_H
#define __FUNC_H

#ifdef __cplusplus
extern "C" {
#endif

void USBApp_Init(void);
void USBApp_SendWelcome(void);
void USBApp_Run(void);
void USBApp_ProcessCommand(char *cmdLine);

#ifdef __cplusplus
}
#endif

#endif /* __FUNC_H */
