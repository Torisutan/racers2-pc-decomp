// The CD player and the switch to streamed music files, slots 22..27 of cPS2SoundInterface's vtable 0x005359f4 (PC
// only, file name [inferred]). Its .obj is 0x004eec10..0x004ef905, between its own start-up code and that of the 3D
// output at 0x004ef910.
#include "SoundEngine.h"
#include "MemorySystem.h"
#include "DustPuffs.h"          // Fatal
#include <stdlib.h>
#include <string.h>
#include "MathsConstants.h"     // TWO_PI: this compiland's copy is 0x006e47e0

// Stop the CD track and the streamed file. (OG 0x004eec30)
void cPS2SoundInterface::StopMusic()
{
    CdStopTrack();
    ReleaseStreamingMusic();
}

// The CD player is driven through MCI, its volume through the mixer. (OG 0x004eec50)
void cPS2SoundInterface::CdPlayTrack(int track)
{
    if (m_noOutput == 0 && m_suspended == 0) {
        if (m_useStreamingMusic) {
            PlayStreamingMusic(track);
            return;
        }
        MCI_PLAY_PARMS play;
        MCI_SET_PARMS set;
        m_cd.lpstrDeviceType = "cdaudio";
        if (m_cdPlaying == 0) {
            if (mciSendCommand(0, MCI_OPEN, MCI_OPEN_TYPE, (DWORD)&m_cd))
                return;
            set.dwTimeFormat = MCI_FORMAT_TMSF;
            if (mciSendCommand(m_cd.wDeviceID, MCI_SET, MCI_SET_TIME_FORMAT, (DWORD)&set)) {
                mciSendCommand(m_cd.wDeviceID, MCI_CLOSE, 0, 0);
                return;
            }
        }
        play.dwCallback = MAKELONG(g_soundInit, 0);
        if (track == -1) {
            play.dwFrom = MCI_MAKE_TMSF(m_cdTrack, 0, 0, 0);
            play.dwTo = MCI_MAKE_TMSF(m_cdTrack + 1, 0, 0, 0);
        } else {
            play.dwFrom = MCI_MAKE_TMSF(track, 0, 0, 0);
            play.dwTo = MCI_MAKE_TMSF(track + 1, 0, 0, 0);
        }
        if (mciSendCommand(m_cd.wDeviceID, MCI_PLAY, MCI_NOTIFY | MCI_FROM | MCI_TO, (DWORD)&play) == 0) {
            m_cdPlaying = 1;
            if (track != -1)
                m_cdTrack = track;
        }
    }
}

// OG 0x004eed90
void cPS2SoundInterface::CdStopTrack()
{
    if (m_noOutput == 0 && m_suspended == 0) {
        if (m_useStreamingMusic) {
            StopStreamingMusic();
            return;
        }
        mciSendCommand(m_cd.wDeviceID, MCI_STOP, 0, 0);
        mciSendCommand(m_cd.wDeviceID, MCI_CLOSE, 0, 0);
        m_cdPlaying = 0;
    }
}

// OG 0x004eedf0
void cPS2SoundInterface::CdSetVol(float left, float right)
{
    if (m_noOutput == 0 && m_suspended == 0) {
        if (left > 1.0f || left < 0.0f)
            Fatal("FPU precision prob %f", left);
        if (m_useStreamingMusic) {
            SetStreamingMusicVolume(left, right);
            return;
        }

        HMIXER mixer = 0;
        UINT numDevices = mixerGetNumDevs();
        if (numDevices != 0 && numDevices <= 1) {
            for (UINT i = 0; i < numDevices; i++) {
                MIXERCAPS caps;
                if (mixerGetDevCaps(i, &caps, sizeof(caps))) {
                    Fatal("Unable to open mixer device (CAPS)");
                    return;
                }
            }
            if (mixerOpen(&mixer, 0, 0, 0, CALLBACK_WINDOW))
                Fatal("Unable to open mixer device (OPEN)");

            MIXERLINE line;
            line.dwComponentType = MIXERLINE_COMPONENTTYPE_SRC_COMPACTDISC;
            line.cbStruct = sizeof(line);
            if (mixerGetLineInfo((HMIXEROBJ)mixer, &line, MIXER_GETLINEINFOF_COMPONENTTYPE))
                Fatal("Unable to get line info - CDSETVOL");

            MIXERCONTROL control;
            MIXERLINECONTROLS controls;
            controls.cbStruct = sizeof(controls);
            controls.dwLineID = line.dwLineID;
            controls.dwControlType = MIXERCONTROL_CONTROLTYPE_VOLUME;
            controls.cbmxctrl = sizeof(control);
            controls.pamxctrl = &control;
            if (mixerGetLineControls((HMIXEROBJ)mixer, &controls, MIXER_GETLINECONTROLSF_ONEBYTYPE))
                Fatal("Unable to open mixer device (OPEN)");

            DWORD volume;
            MIXERCONTROLDETAILS details;
            details.cbStruct = sizeof(details);
            details.dwControlID = control.dwControlID;
            details.cChannels = 1;
            details.cMultipleItems = 0;
            details.cbDetails = sizeof(volume);
            details.paDetails = &volume;
            if (mixerGetControlDetails((HMIXEROBJ)mixer, &details, MIXER_GETCONTROLDETAILSF_VALUE))
                Fatal("Unable to get volume from mixer device");
            volume = left * 65535.0f;
            if (volume > 0xffff)
                Fatal("Range check failed %u", volume);
            if (mixerSetControlDetails((HMIXEROBJ)mixer, &details, MIXER_SETCONTROLDETAILSF_VALUE))
                Fatal("Unable to set volume from mixer device");
            if (mixerClose(mixer))
                Fatal("Unable to close mixer device");
        }
    }
}

// OG 0x004ef060
void cPS2SoundInterface::CdGetVol(float &left, float &right)
{
    if (m_noOutput == 0 && m_suspended == 0) {
        if (m_useStreamingMusic) {
            GetStreamingMusicVolume(left, right);
            return;
        }

        HMIXER mixer = 0;
        UINT numDevices = mixerGetNumDevs();
        if (numDevices != 0 && numDevices <= 1) {
            for (UINT i = 0; i < numDevices; i++) {
                MIXERCAPS caps;
                if (mixerGetDevCaps(i, &caps, sizeof(caps))) {
                    Fatal("Unable to open mixer device (CAPS)");
                    return;
                }
            }
            if (mixerOpen(&mixer, 0, 0, 0, CALLBACK_WINDOW))
                Fatal("Unable to open mixer device (OPEN)");

            MIXERLINE line;
            line.dwComponentType = MIXERLINE_COMPONENTTYPE_SRC_COMPACTDISC;
            line.cbStruct = sizeof(line);
            if (mixerGetLineInfo((HMIXEROBJ)mixer, &line, MIXER_GETLINEINFOF_COMPONENTTYPE))
                Fatal("Unable to get line info - CDSETVOL");

            MIXERCONTROL control;
            MIXERLINECONTROLS controls;
            controls.cbStruct = sizeof(controls);
            controls.dwLineID = line.dwLineID;
            controls.dwControlType = MIXERCONTROL_CONTROLTYPE_VOLUME;
            controls.cbmxctrl = sizeof(control);
            controls.pamxctrl = &control;
            if (mixerGetLineControls((HMIXEROBJ)mixer, &controls, MIXER_GETLINECONTROLSF_ONEBYTYPE))
                Fatal("Unable to open mixer device (OPEN)");

            DWORD volume;
            MIXERCONTROLDETAILS details;
            details.cbStruct = sizeof(details);
            details.dwControlID = control.dwControlID;
            details.cChannels = line.cChannels;
            details.cMultipleItems = control.cMultipleItems;
            details.cbDetails = sizeof(volume);
            details.paDetails = &volume;
            if (mixerGetControlDetails((HMIXEROBJ)mixer, &details, MIXER_GETCONTROLDETAILSF_VALUE))
                Fatal("Unable to get volume from mixer device");
            right = left = volume * (1.0f / 65535.0f);
            if (left > 1.0f || left < 0.0f)
                Fatal("FPU precision prob %f", left);
            if (mixerClose(mixer))
                Fatal("Unable to close mixer device");
        }
    }
}

// OG 0x004ef2a0
void cPS2SoundInterface::CdPauseTrack(int pause)
{
    if (m_noOutput == 0 && m_suspended == 0) {
        if (m_useStreamingMusic) {
            PauseStreamingMusic(pause);
            return;
        }
        m_cd.lpstrDeviceType = (LPCSTR)MCI_DEVTYPE_CD_AUDIO;
        if (mciSendCommand(0, MCI_OPEN, MCI_OPEN_TYPE | MCI_OPEN_TYPE_ID, (DWORD)&m_cd)) {
            MessageBox(0, "Couldn't open CD player", "Error", MB_ICONSTOP);
            return;
        }
        if (pause)
            mciSendCommand(m_cd.wDeviceID, MCI_PAUSE, 0, 0);
        else
            mciSendCommand(m_cd.wDeviceID, MCI_RESUME, 0, 0);
        mciSendCommand(m_cd.wDeviceID, MCI_CLOSE, 0, 0);
    }
}

// From here on the music comes from files, not from the CD. (OG 0x004ef360)
void cPS2SoundInterface::CdSetStreamingMusic(const sFileName &file, int loop)
{
    if (m_noOutput == 0 && m_suspended == 0) {
        m_useStreamingMusic = 1;
        strcpy(m_musicPath, file.name);
    }
}

// The file of a track is m_musicPath, a dot and the track's number. (OG 0x004ef3b0)
void cPS2SoundInterface::PlayStreamingMusic(int track)
{
    char name[0x80];
    char number[0x20];

    m_cdTrack = track;
    strcpy(name, m_musicPath);
    strcat(name, ".");
    strcat(name, itoa(track, number, 10));
    MultiByteToWideChar(CP_ACP, 0, name, -1, m_musicFile, 0xff);
    if (m_music == 0) {
        cMemorySystem::GetMemorySys()->engineShutdown = 1;
        m_music = new cStreamingMusic(name, 1, gpSoundOutput->m_device);
        cMemorySystem::GetMemorySys()->engineShutdown = 0;
        m_musicCreated = 1;
        float volume = m_musicVolume;
        SetStreamingMusicVolume(volume, volume);
    } else {
        m_music->ChangeFile(name);
    }
    m_music->Play(0, -1);
    m_musicStarted = 1;
}

// Music streaming, PC-only. (OG 0x004ef520)
void cPS2SoundInterface::StopStreamingMusic()
{
    if (m_musicCreated && m_musicStarted) {
        m_music->Stop();
        m_musicStarted = 0;
    }
}

// OG 0x004ef550
void cPS2SoundInterface::PauseStreamingMusic(int pause)
{
}

// OG 0x004ef560
void cPS2SoundInterface::SetStreamingMusicVolume(float left, float right)
{
    m_musicVolume = VolumeToPower(left);
    if (m_musicCreated && m_music)
        m_music->SetVolume(left);
}

// OG 0x004ef5a0
void cPS2SoundInterface::GetStreamingMusicVolume(float &left, float &right)
{
    left = right = m_musicVolume;
}

// The player lives on the CRT heap, so the engine heap is bypassed while it is freed. (OG 0x004ef5c0)
void cPS2SoundInterface::ReleaseStreamingMusic()
{
    if (m_useStreamingMusic && m_musicCreated) {
        StopStreamingMusic();
        cMemorySystem::GetMemorySys()->engineShutdown = 1;
        delete m_music;
        cMemorySystem::GetMemorySys()->engineShutdown = 0;
        m_music = 0;
        m_musicCreated = 0;
    }
}
