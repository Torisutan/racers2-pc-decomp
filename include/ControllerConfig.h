#ifndef LR2_CONTROLLERCONFIG_H
#define LR2_CONTROLLERCONFIG_H

// Controller Config.cpp — cControllerConfig: the per-player controller button-mapping configuration state.
// PS2 oracle: Controller Config.cpp. PC cluster ~0x004158b0-0x00416c00. The live mapping table hangs off
// this+0x104 (each record 8 bytes: {code@+0, button@+4 / dev-face fields}); two player banks (2 + 9 rows).
struct cControllerConfig {
    // The 3rd argument is the oracle eDeviceType enum; modelled as int here (its enumerators are not yet
    // known — only the sentinel value 3 is exercised). [inferred param type]
    int HasOtherPlayerAlreadyMappedThisButton(int button, int code, int deviceType) const;  // 0x00416aa0 (PS2 0x32aff0)
    void ShutDown();  // 0x004158b0 (PS2 0x3299f0) — tear down the two cStringSelect widgets @+0x180/+0x17c
};

#endif // LR2_CONTROLLERCONFIG_H
