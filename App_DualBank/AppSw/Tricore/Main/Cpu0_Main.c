/**
 * \file Cpu0_Main.c
 * \brief System initialisation and main program implementation.
 *
 * \version iLLD_Demos_1_0_1_7_0
 * \copyright Copyright (c) 2014 Infineon Technologies AG. All rights reserved.
 *
 *
 *                                 IMPORTANT NOTICE
 *
 *
 * Infineon Technologies AG (Infineon) is supplying this file for use
 * exclusively with Infineon's microcontroller products. This file can be freely
 * distributed within development tools that are supporting such microcontroller
 * products.
 *
 * THIS SOFTWARE IS PROVIDED "AS IS".  NO WARRANTIES, WHETHER EXPRESS, IMPLIED
 * OR STATUTORY, INCLUDING, BUT NOT LIMITED TO, IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE APPLY TO THIS SOFTWARE.
 * INFINEON SHALL NOT, IN ANY CIRCUMSTANCES, BE LIABLE FOR SPECIAL, INCIDENTAL,
 * OR CONSEQUENTIAL DAMAGES, FOR ANY REASON WHATSOEVER.
 */

 /******************************************************************************/
 /*----------------------------------Includes----------------------------------*/
 /******************************************************************************/
#include "Brd_led.h"
#include "ScuClock.h"
#include <Tc234_Modules/Tmr/Tmr.h>
#include "Cpu0_Main.h"
#include "SysSe/Bsp/Bsp.h"
#include "_PinMap/IfxPort_PinMap.h"
#include  "_Reg/IfxScu_reg.h"
#include "App_bootloader.h"
#include "IfxMultican.h"
#include    "Can.h"
#include "custom_delay.h"
#include <Tc234_Modules/Flash/Flash.h>
#include "Boot_DualBank.h"





/******************************************************************************/
/*-------------------------Function Implementations---------------------------*/
/******************************************************************************/

/** \brief Main entry point after CPU boot-up.
 *
 *  It initialise the system and enter the endless loop that handles the demo
 */

uint32 ResetStatus_Previous(void)
{
    uint32 rststat;

    volatile Ifx_SCU_RSTSTAT* scu_rststat = &SCU_RSTSTAT;
    rststat = scu_rststat->U;

    IfxScuWdt_clearSafetyEndinit(IfxScuWdt_getSafetyWatchdogPassword());
    volatile Ifx_SCU_RSTCON2* scu_rstcon2 = &SCU_RSTCON2;
    scu_rstcon2->B.CLRC = 1;
    IfxScuWdt_setSafetyEndinit(IfxScuWdt_getSafetyWatchdogPassword());

    return rststat;
}

uint32 resetReason;
boolean isPowerOnReset;
//int main( int argc, char *argv[] )
void core0_main(void)
{
    //	uint32 *p = (uint32 *)0x70000000;
    //	*p = 0;
        /*
         * !!WATCHDOG0 AND SAFETY WATCHDOG ARE DISABLED HERE!!
         * Enable the watchdog in the demo if it is required and also service the watchdog periodically
         * */
    IfxScuWdt_disableCpuWatchdog(IfxScuWdt_getCpuWatchdogPassword());
    IfxScuWdt_disableSafetyWatchdog(IfxScuWdt_getSafetyWatchdogPassword());

    //    IfxCpu_disableInterrupts();

    IfxScuClock_init();

    delay_init();

    BrdLed_init();

    /* Dual Bank: initialize flag system (APP mode, no jump) */
    Boot_DualBank_Init();

    /* Read reset reason */
    resetReason = SCU_RSTSTAT.U;
    isPowerOnReset = (resetReason & 0x01) != 0;



    /* Init UDS / CAN diagnostics */
    AppBL_init();
    // measureEraseTime
//    MeasureEraseBankA_Time();
    IfxCpu_enableInterrupts();
    while (TRUE)
    {
        /* app main */
        AppBL_main();

        /* brd */
        BrdLed_main();


    }
}

