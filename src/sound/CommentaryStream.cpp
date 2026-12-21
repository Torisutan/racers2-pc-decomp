// CommentaryStream.cpp [inferred file name] -- the race commentary player and its asynchronous file reads. Its own
// .obj: 0x004f20f0 (the start-up 2*PI) to 0x004f2fab, up to the 2*PI 0x004f2fc0 of the next one. PC-only.
// Not written: the constructor 0x004f2110, Update 0x004f2270, Play 0x004f2450, 0x004f2740 and CreatePlaybackBuffer
// 0x004f2ec0 hold an inline `int 3`; 0x004f2990 and 0x004f29f0 need the libvorbis types.
#include "MathsConstants.h"      // TWO_PI: this compiland's copy is 0x006e4e10
#include <windows.h>
#include <mmsystem.h>
#include <dsound.h>
#include <string.h>
#include "CommentaryStream.h"
#include "SoundEngine.h"         // CopyBlock

sAsyncRead gAsyncReads[MAX_ASYNC_READS];

// OG 0x004f2250
cCommentaryStream::~cCommentaryStream()
{
    Stop();
    m_buffer->Release();
    CloseHandle(m_file);
}

// Stops the buffer and fills it with silence. (OG 0x004f24e0)
void cCommentaryStream::Stop()
{
    m_playing = 0;
    m_buffer->Stop();
    void *data = 0;
    DWORD size = 0;
    if (m_buffer->Lock(0, 0, &data, &size, 0, 0, DSBLOCK_ENTIREBUFFER) == DS_OK) {
        memset(data, 0, size);
        m_buffer->Unlock(data, size, 0, 0);
    }
}

// OG 0x004f2560
void cCommentaryStream::SetVolume(float volume)
{
    m_buffer->SetVolume((long)((volume * 4.0f - 4.0f) * 1000.0f));
}

// OG 0x004f2590
int cCommentaryStream::IsDecoding()
{
    return m_decoding;
}

// OG 0x004f25a0
int StartAsyncRead(HANDLE file, int offset, void *dest, DWORD size)
{
    for (int i = 0; i < MAX_ASYNC_READS; i++) {
        if (gAsyncReads[i].m_active == 0) {
            sAsyncRead *read = &gAsyncReads[i];
            read->m_file = file;
            read->m_size = size;
            read->m_dest = dest;
            read->m_overlapped = 0;
            if (dest == 0)
                read->m_dest = read->m_buffer;
            read->m_active = 1;
            if (!ReadFile(file, read->m_buffer, size, &read->m_bytesRead, 0))
                return -1;
            return i;
        }
    }
    return -1;
}

// OG 0x004f2610
int WaitForAsyncRead(int index, DWORD *bytesRead)
{
    *bytesRead = 0;
    if (index < 0)
        return 0;
    sAsyncRead *read = &gAsyncReads[index];
    if (read->m_overlapped == 1) {
        if (!GetOverlappedResult(read->m_file, &read->m_overlap, &read->m_bytesRead, TRUE)) {
            read->m_active = 0;
            return 0;
        }
    }
    if (read->m_dest != read->m_buffer)
        CopyBlock(read->m_dest, read->m_buffer, read->m_bytesRead);
    *bytesRead = read->m_bytesRead;
    read->m_active = 0;
    return 1;
}

// OG 0x004f2690
int GetNumAsyncReads()
{
    int count = 0;
    for (int i = 0; i < MAX_ASYNC_READS; i++) {
        if (gAsyncReads[i].m_active == 1)
            count++;
    }
    return count;
}

// Looks for a read that is over, from *index on; it ends there even if it failed. (OG 0x004f26b0)
int FindFinishedAsyncRead(int *index)
{
    for (int i = *index; i < MAX_ASYNC_READS; i++) {
        sAsyncRead *read = &gAsyncReads[i];
        if (read->m_active == 1) {
            if (read->m_overlapped == 1) {
                if (!GetOverlappedResult(read->m_file, &read->m_overlap, &read->m_bytesRead, FALSE)) {
                    if (GetLastError() == ERROR_IO_PENDING)
                        continue;
                    read->m_bytesRead = 0;
                }
            }
            read->m_active = 0;
            *index = i;
            return 1;
        }
    }
    return 0;
}

// OG 0x004f2730
sAsyncRead *GetAsyncRead(int index)
{
    return &gAsyncReads[index];
}

// OG 0x004f2ea0
void cCommentaryStream::ReleasePlaybackBuffer()
{
    Stop();
    m_buffer->Release();
    m_buffer = 0;
}
