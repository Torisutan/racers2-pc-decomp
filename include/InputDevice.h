#ifndef LR2_INPUTDEVICE_H
#define LR2_INPUTDEVICE_H

// cInputDevice -- one physical input device. Slot names from the PS2 vtable __vt__12cInputDevice
// (0x0039a6f0, PS2 Inputs.cpp): slots 4..24 below in order (PC slot = (PS2 offset - 8) / 4); the PS2
// slots 0..3 are null and stay unnamed. PC users: cLegoSkeleton::SetFeedback (9/11/12, and 14/21 via
// cLegoRacerFeedback), cLegoRacer::ShutDownObject (17/6).
struct cInputDevice {
    virtual int  ReadState(int unused);                          // slot 0 [inferred]: cInputManager::Poll
                                                                 //   (0x004af170) calls it with 1 on every enabled device
    virtual int   IsButtonPressed(int button);                    // slot 1 [inferred]
    virtual float GetButtonValue(int button);                     // slot 2 [inferred] 1 when pressed, else 0
    virtual float GetAxisValue(int axis);                         // slot 3 [inferred] -1..1
    virtual int  GetButtonsNum() const;                          // slot 4
    virtual int  GetAxesNum() const;                             // slot 5
    virtual void SwitchForceFeedBack(int on);                    // slot 6
    virtual int  IsDeviceConnected() const;                      // slot 7
    virtual void Shutdown();                                     // slot 8
    virtual int  IsAForceFeedbackDevice() const;                 // slot 9
    virtual void ApplyConstantForce(unsigned int dir, float mag);// slot 10
    virtual void ApplySpring(float k);                           // slot 11
    virtual void ApplyFriction(float k);                         // slot 12
    virtual void ApplyJolt(float mag);                           // slot 13
    virtual void ApplySinePeriodic(float a, float b);            // slot 14
    virtual void ApplySquarePeriodic(float a, float b, float c); // slot 15
    virtual void ApplyRumble(float a, float b, float c);         // slot 16
    virtual void RemoveAllForces();                              // slot 17
    virtual void RemoveConstantForce();                          // slot 18
    virtual void RemoveSpring();                                 // slot 19
    virtual void RemoveFriction();                               // slot 20
    virtual void RemoveSinePeriodic();                           // slot 21
    virtual void RemoveSquarePeriodic();                         // slot 22
    virtual void RemoveJolt();                                   // slot 23
    virtual void RemoveRumble();                                 // slot 24

    // Data: only what every PC device agrees on. +0x04 is zeroed by the base ctor that VC6 inlines into
    // cGameController::cGameController (0x004ed8c0, base vptr 0x00536ed4 -- slots 0..3 _purecall) and is
    // the 'enabled' flag cInputManager::Initialise sets; +0x08 is the device type the derived ctors store
    // (keyboard 1, joystick 3). Names [inferred]. The DirectInput members (+0x0c..) live in the PC
    // subclasses -- PS2's cInputDevice is cross-platform.
    int enabled;   // +0x04
    int type;      // +0x08
    cInputDevice() : enabled(0) {}
};

// TODO(inputdevice-merge): src/dinput/DInput.cpp still models this class as a raw manual-vtable struct
// (cInputDeviceVtbl + data prefix) and does not include this header; merge the two.

#endif // LR2_INPUTDEVICE_H
