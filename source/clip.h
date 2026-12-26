// nothing switch in here, so a pc runs the exact same code n i dont have to test on my couch
#pragma once
#include "platform.h"

#include <atomic>
#include <memory>

struct ClipFile {
    virtual ~ClipFile() {}
    virtual int64_t size() = 0;
    virtual bool read(int64_t off, void* out, size_t n) = 0;
};

struct AVFormatContext;
struct AVIOContext;
struct AVCodecContext;

// ffmpeg on top of a ClipFile. whoever opened it owns it, quit is the only thing other threads may touch
struct ClipReader {
    std::atomic<bool> quit{false};
    AVFormatContext* fmt = nullptr;
    int vi = -1, ai = -1;
    double t0 = 0;

    ~ClipReader() { close(); }
    bool openFile(std::unique_ptr<ClipFile> f);
    AVCodecContext* codec(int stream, int threads);
    void close();

  protected:
    std::unique_ptr<ClipFile> file;

  private:
    int64_t at = 0;
    AVIOContext* io = nullptr;
    static int ioRead(void* u, uint8_t* out, int n);
    static int64_t ioSeek(void* u, int64_t off, int how);
};

// rate = stereo samples a sec for clipMix, 0 = no speakers. open runs on the player's own thread, ang bagal ng sd cards
void clipOpen(std::function<std::unique_ptr<ClipFile>()> open, int rate);
// any time, even while clipMix is running. that one says the last 10ms by itself. wait = fully dead when it returns, for exit
void clipClose(bool wait);
void clipPause(bool p);
void clipSeek(double sec);
// every frame while a finger drags, then clipSeek when it lets go. only the full pictures, thats why it can keep up
void clipScrub(double sec);
ClipNow clipNow();
SDL_Texture* clipTexture(SDL_Renderer* r);
// audio thread. hook it once n leave it there, no clip = no sound
void clipMix(int16_t* out, int n);
