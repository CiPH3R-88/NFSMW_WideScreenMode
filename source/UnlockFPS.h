#pragma once
#ifndef NFSMW_WIDESCREENFIX_UNLOCKFPS_H
#define NFSMW_WIDESCREENFIX_UNLOCKFPS_H

#include <windows.h>
#include <mmsystem.h>
#include <cstdint>
#include <cstring>
#include "MemoryTools.h"

#pragma comment(lib, "winmm.lib")

namespace UnlockFPS {
    // Verified speed.exe v1.3 addresses (uncapped render loop + 60 Hz fixed physics)
    // FE Garage 60 FPS lock (gameflow == 3) is already handled by SimRate::Init (LockGarageFPS).
    constexpr uintptr_t ADDR_SCHEDULER_JP        = 0x00642EBD; // Scheduler::Slice - jp loc_642EDA (7A 1B -> EB 1B uncap)
    constexpr uintptr_t ADDR_THREAD_YIELD_CALL   = 0x00642ED2; // Scheduler::Slice - call j_bThreadYield__Fi (E8 29 A0 00 00)

    inline constexpr uint8_t kOrigSchedulerJpByte     = 0x7A;
    inline constexpr uint8_t kOrigThreadYieldBytes[5] = { 0xE8, 0x29, 0xA0, 0x00, 0x00 };

    inline bool s_Initialized       = false;
    inline bool s_SchedulerPatched  = false;
    inline bool s_YieldNopped       = false;

    inline bool ValidateBytes(uintptr_t address, const uint8_t* expected, size_t size) {
        return std::memcmp(reinterpret_cast<const void*>(address), expected, size) == 0;
    }

    inline void Init(bool enable, int simRate) {
        if (s_Initialized || !enable) return;

        // Required baseline: SimRate must be OFF (0) when UnlockFPS is active
        if (simRate != 0) return;

        s_Initialized = true;

        // Request 1ms Windows timer precision
        timeBeginPeriod(1);

        // Uncap render loop: bypass 60 FPS thread sleep in Scheduler::Slice
        if (ValidateBytes(ADDR_SCHEDULER_JP, &kOrigSchedulerJpByte, 1)) {
            MemoryTools::Write<uint8_t>(ADDR_SCHEDULER_JP, 0xEB);
            s_SchedulerPatched = true;
        }
        if (ValidateBytes(ADDR_THREAD_YIELD_CALL, kOrigThreadYieldBytes, sizeof(kOrigThreadYieldBytes))) {
            MemoryTools::MakeNOP(ADDR_THREAD_YIELD_CALL, 5);
            s_YieldNopped = true;
        }
    }

    inline void Shutdown() {
        if (!s_Initialized) return;

        if (s_YieldNopped) {
            MemoryTools::WriteBytes(ADDR_THREAD_YIELD_CALL, kOrigThreadYieldBytes, sizeof(kOrigThreadYieldBytes));
            s_YieldNopped = false;
        }

        if (s_SchedulerPatched) {
            MemoryTools::Write<uint8_t>(ADDR_SCHEDULER_JP, kOrigSchedulerJpByte);
            s_SchedulerPatched = false;
        }

        timeEndPeriod(1);
        s_Initialized = false;
    }
}

#endif // NFSMW_WIDESCREENFIX_UNLOCKFPS_H
