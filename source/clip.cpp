#if defined(__SWITCH__) || defined(HAVE_FFMPEG)
#include "clip.h"
#include "platform.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswresample/swresample.h>
}

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

int ClipReader::ioRead(void* u, uint8_t* out, int n) {
    ClipReader& p = *(ClipReader*)u;
    n = (int)std::min<int64_t>(n, p.file->size() - p.at);
    if (p.quit) return AVERROR_EXIT;
    if (n <= 0) return AVERROR_EOF;
    if (!p.file->read(p.at, out, n)) return AVERROR(EIO);
    p.at += n;
    return n;
}
int64_t ClipReader::ioSeek(void* u, int64_t off, int how) {
    ClipReader& p = *(ClipReader*)u;
    int64_t size = p.file->size();
    how &= ~AVSEEK_FORCE;
    if (how == AVSEEK_SIZE) return size;
    int64_t to = how == SEEK_CUR ? p.at + off : how == SEEK_END ? size + off : off;
    return to < 0 || to > size ? AVERROR(EINVAL) : p.at = to;
}
bool ClipReader::openFile(std::unique_ptr<ClipFile> f) {
    av_log_set_level(AV_LOG_QUIET);
    file = std::move(f);
    if (!file || file->size() <= 0) return false;
    const int BUF = 65536;
    unsigned char* b = (unsigned char*)av_malloc(BUF);
    io = b ? avio_alloc_context(b, BUF, 0, this, ioRead, nullptr, ioSeek) : nullptr;
    fmt = avformat_alloc_context();
    if (!io || !fmt) return false;
    fmt->pb = io;
    fmt->interrupt_callback.callback = [](void* u) -> int { return ((ClipReader*)u)->quit; };
    fmt->interrupt_callback.opaque = this;
    fmt->max_analyze_duration = AV_TIME_BASE / 2;
    if (avformat_open_input(&fmt, nullptr, av_find_input_format("mp4"), nullptr) < 0) return false;
    if (avformat_find_stream_info(fmt, nullptr) < 0) return false;
    vi = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (vi < 0) return false;
    ai = av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, vi, nullptr, 0);
    for (int i = 0; i < (int)fmt->nb_streams; i++) if (i != vi && i != ai) fmt->streams[i]->discard = AVDISCARD_ALL;
    if (fmt->start_time != AV_NOPTS_VALUE) t0 = (double)fmt->start_time / AV_TIME_BASE;
    return true;
}
AVCodecContext* ClipReader::codec(int i, int threads) {
    AVStream* s = fmt->streams[i];
    const AVCodec* d = avcodec_find_decoder(s->codecpar->codec_id);
    AVCodecContext* c = d ? avcodec_alloc_context3(d) : nullptr;
    if (!c) return nullptr;
    c->thread_count = threads;
    c->pkt_timebase = s->time_base;
    if (avcodec_parameters_to_context(c, s->codecpar) < 0 || avcodec_open2(c, d, nullptr) < 0) avcodec_free_context(&c);
    return c;
}
void ClipReader::close() {
    avformat_close_input(&fmt);
    if (io) av_freep(&io->buffer);
    avio_context_free(&io);
    file.reset();
}

struct Pic { AVFrame* f; double t; };
struct Key { double t; int64_t at; int size; };

struct Player : ClipReader {
    std::function<std::unique_ptr<ClipFile>()> opener;
    int rate = 48000;
    bool ears = false;
    std::thread th;

    // decoder thread only, wag mo galawin from anywhere else. everything under m is shared, so lock m first
    AVCodecContext *vid = nullptr, *aud = nullptr;
    SwrContext* swr = nullptr;
    AVFrame* tmp = nullptr;
    std::deque<AVPacket*> vq, aq;
    std::vector<int16_t> snd;
    std::vector<Key> keys;
    double from = 0, lastV = 0;
    bool eof = false;

    std::mutex m;
    std::condition_variable cv;
    std::deque<Pic> pics;
    std::vector<int16_t> pcm, tail;
    size_t pcmAt = 0;
    double clk = 0, blk = 0, lat = 0, len = 0, jump = -1, seen = -1;
    Uint64 stamp = 0;
    float gain = 0;
    bool open = false, dead = false, paused = false, over = false;
    bool hold = true;
    bool first = true;
    bool scrub = false;   // then jump just follows the finger, n nobody finishes it till clipSeek
    bool vEnd = false, aEnd = false;

    int left() const { return (int)((pcm.size() - pcmAt) / 2); }
    bool enough() const { return (vEnd || (pics.size() >= 3 && pics.back().t > clk)) && (aEnd || left() >= rate / 10); }

    // what ur ears get this very moment, not clk. the block we just handed over, nakapila pa yan behind another one
    double hear() const {
        double e = (double)(SDL_GetPerformanceCounter() - stamp) / SDL_GetPerformanceFrequency();
        return clk - blk + std::min(e, blk) - lat;
    }

    static int16_t mix(int a, float b) { return (int16_t)std::max(-32768, std::min(32767, a + (int)b)); }
    void cutSound() {
        for (int i = 0, k = std::min(left(), (int)(gain * rate / 100)); i < k * 2; i++) tail.push_back((int16_t)(pcm[pcmAt + i] * (gain - i / 2 * 100.f / rate)));
        pcm.clear();
        pcmAt = 0;
        gain = 0;
    }
    // the clock only moves when samples leave thru here, so speakers set the pace. eyes forgive a late picture, ears never do
    void take(int16_t* out, int n) {
        bool go = open && !paused && !over && jump < 0;
        if (go && hold) go = enough();
        if (go) hold = false;
        const int FADE = rate / 100;   // cutting a sound off mid wave goes *pok*, so ease it
        for (size_t i = 0; i < tail.size() && i < (size_t)n * 2 && out; i++) out[i] = mix(out[i], tail[i]);
        tail.clear();
        int have = left(), cnt = 0;
        if (go) {
            cnt = aEnd ? n : std::min(n, have);
            if (cnt < n) hold = true;
        } else if (gain > 0) cnt = std::min(std::min(n, have), (int)std::ceil(gain * FADE));
        int real = std::min(cnt, have);
        const int16_t* s = pcm.data() + pcmAt;
        for (int i = 0; i < real && out; i++) {
            gain = go ? std::min(1.f, gain + 1.f / FADE) : std::max(0.f, gain - 1.f / FADE);
            for (int c = i * 2; c < i * 2 + 2; c++) out[c] = mix(out[c], s[c] * gain);
        }
        if (!go && !real) gain = 0;
        pcmAt += real * 2;
        if (pcmAt > (size_t)rate) { pcm.erase(pcm.begin(), pcm.begin() + pcmAt); pcmAt = 0; }
        blk = (double)cnt / rate;
        clk += blk;
        stamp = SDL_GetPerformanceCounter();
    }

    void dropPics() { for (auto& p : pics) av_frame_free(&p.f); pics.clear(); }
    static void dropPackets(std::deque<AVPacket*>& q) { for (auto& p : q) av_packet_free(&p); q.clear(); }

    bool start() {
        tmp = av_frame_alloc();
        if (!tmp || !openFile(opener())) return false;
        if (!(vid = codec(vi, 3))) return false;   // 3 = every core the console lets us touch
        if (ai >= 0 && !(aud = codec(ai, 1))) fmt->streams[ai]->discard = AVDISCARD_ALL;
        findKeys();
        std::lock_guard<std::mutex> l(m);
        if (fmt->duration > 0) len = (double)fmt->duration / AV_TIME_BASE;
        aEnd = !aud;
        open = true;
        return true;
    }

    void findKeys() {
        AVStream* s = fmt->streams[vi];
        while (!quit && !eof && vq.empty()) readMore();
        const int64_t showsLater = vq.empty() || vq[0]->pts == AV_NOPTS_VALUE || vq[0]->dts == AV_NOPTS_VALUE ? 0 : vq[0]->pts - vq[0]->dts;
        for (int i = 0, n = avformat_index_get_entries_count(s); i < n; i++) {
            const AVIndexEntry* e = avformat_index_get_entry(s, i);
            if (!(e->flags & AVINDEX_KEYFRAME) || e->flags & AVINDEX_DISCARD_FRAME || e->pos < 0 || e->pos + e->size > file->size()) continue;
            keys.push_back(Key{(e->timestamp + showsLater) * av_q2d(s->time_base) - t0, e->pos, e->size});
        }
    }
    int closest() const {
        if (keys.empty()) return -1;
        const double have = pics.empty() ? seen : pics.back().t;
        size_t i = std::lower_bound(keys.begin(), keys.end(), jump, [](const Key& k, double t) { return k.t < t; }) - keys.begin();
        if (i == keys.size() || (i && jump - keys[i - 1].t < keys[i].t - jump)) i--;
        return std::fabs(keys[i].t - have) < .001 ? -1 : (int)i;
    }

    double when(int s) const {
        int64_t t = tmp->best_effort_timestamp;
        return t == AV_NOPTS_VALUE ? NAN : t * av_q2d(fmt->streams[s]->time_base) - t0;
    }
    void gotPic(bool alone = false) {
        double t = alone ? from : when(vi);
        lastV = std::isnan(t) ? lastV + 1 / 30. : t;
        if (lastV < from - 1 / 60.) return;
        bool good = tmp->format == AV_PIX_FMT_YUV420P || tmp->format == AV_PIX_FMT_YUVJ420P;
        AVFrame* f = good ? av_frame_alloc() : nullptr;
        if (f) av_frame_move_ref(f, tmp);
        std::lock_guard<std::mutex> l(m);
        if (!good) dead = true;
        else if (alone ? !scrub : jump >= 0) av_frame_free(&f);
        else if (f) {
            if (alone) { dropPics(); first = true; }
            pics.push_back(Pic{f, lastV});
        }
    }
    void gotSound() {
        if (!swr) {
            AVChannelLayout two;
            av_channel_layout_default(&two, 2);
            if (swr_alloc_set_opts2(&swr, &two, AV_SAMPLE_FMT_S16, rate, &tmp->ch_layout, (AVSampleFormat)tmp->format, tmp->sample_rate, 0, nullptr) < 0 || swr_init(swr) < 0) { swr_free(&swr); return; }
        }
        int n = swr_get_out_samples(swr, tmp->nb_samples);
        if (n <= 0) return;
        snd.resize(n * 2);
        uint8_t* o = (uint8_t*)snd.data();
        n = swr_convert(swr, &o, n, (const uint8_t**)tmp->extended_data, tmp->nb_samples);
        if (n <= 0) return;
        double t = when(ai);
        std::lock_guard<std::mutex> l(m);
        if (jump >= 0) return;
        int gap = std::isnan(t) ? 0 : (int)std::lround(std::max(-60., std::min(60., t - clk - (double)left() / rate)) * rate), cut = 0;
        if (gap > rate / 50) pcm.resize(pcm.size() + gap * 2, 0);
        else if (gap < -rate / 50) cut = std::min(n, -gap);
        pcm.insert(pcm.end(), snd.begin() + cut * 2, snd.begin() + n * 2);
    }

    // empty queue sends a null on purpose, thats how ffmpeg knows to cough up what its sitting on. no null, literally no ending
    template <class F> void feed(AVCodecContext* c, std::deque<AVPacket*>& q, bool& end, F got) {
        AVPacket* p = nullptr;
        if (!q.empty()) { p = q.front(); q.pop_front(); }
        avcodec_send_packet(c, p);
        av_packet_free(&p);
        int r = 0;
        while (!quit && (r = avcodec_receive_frame(c, tmp)) >= 0) { got(); av_frame_unref(tmp); }
        if (r == AVERROR_EOF) { std::lock_guard<std::mutex> l(m); end = true; }
    }
    void readMore() {
        AVPacket* p = av_packet_alloc();
        if (!p || av_read_frame(fmt, p) < 0) { eof = true; av_packet_free(&p); return; }
        if (p->stream_index == vi) vq.push_back(p);
        else if (aud && p->stream_index == ai) aq.push_back(p);
        else av_packet_free(&p);
    }
    void doJump(double to) {
        dropPackets(vq);
        dropPackets(aq);
        // video can only start from a full picture, so land on the one before n sprint to the real spot
        av_seek_frame(fmt, vi, (int64_t)((to + t0) / av_q2d(fmt->streams[vi]->time_base)), AVSEEK_FLAG_BACKWARD);
        avcodec_flush_buffers(vid);
        if (aud) avcodec_flush_buffers(aud);
        eof = false;
        from = lastV = to;
    }

    // straight out of the file, cause ffmpeg's seek lands on the one BEFORE it when there are b frames
    void peek(int i) {
        const Key k = keys[i];
        bool got = false;
        dropPackets(vq);
        avcodec_flush_buffers(vid);
        vid->skip_loop_filter = vid->skip_frame = AVDISCARD_DEFAULT;
        from = k.t;
        AVPacket* p = av_packet_alloc();
        if (p && av_new_packet(p, k.size) >= 0 && file->read(k.at, p->data, k.size)) {
            vq.push_back(p);
            for (int j = 0; j < 2; j++) feed(vid, vq, vEnd, [&] { got = true; gotPic(true); });
        } else av_packet_free(&p);
        if (!got) keys.erase(keys.begin() + i);
    }

    void run() {
        if (!start()) { std::lock_guard<std::mutex> l(m); dead = true; return; }
        for (;;) {
            bool v, a;
            int key = -1;
            double to = -1, now;
            {
                std::unique_lock<std::mutex> l(m);
                auto wantV = [&] { return !vEnd && pics.size() < 6; };
                auto wantA = [&] { return !aEnd && left() < rate / 2; };
                cv.wait(l, [&] { return quit || (!dead && (scrub ? closest() >= 0 : jump >= 0 || wantV() || wantA())); });
                if (quit) return;
                if (scrub) key = closest();
                else if (jump >= 0) {
                    to = std::max(0., std::min(jump, len - .1));
                    dropPics();
                    cutSound();
                    clk = to; blk = 0; jump = -1;
                    hold = first = true;
                    vEnd = false;
                    aEnd = !aud;
                }
                v = wantV();
                a = wantA() && !(v && first && pics.empty());
                now = hear();
                if (now - lastV > .6 && to < 0) hold = true;
            }
            if (key >= 0) { peek(key); continue; }
            if (to >= 0) { doJump(to); continue; }
            if (a && (eof || !aq.empty())) feed(aud, aq, aEnd, [&] { gotSound(); });
            else if (v && (eof || vq.size() > 60 || (!a && !vq.empty()))) {
                // cpu cant keep up? skip the pretty stuff, then whole pictures nobody else needs. .6s behind = the clock waits too
                double late = now - lastV;
                vid->skip_loop_filter = late > .3 ? AVDISCARD_ALL : late > .1 || lastV < from ? AVDISCARD_NONREF : AVDISCARD_DEFAULT;
                vid->skip_frame = late > .3 || lastV < from - .2 ? AVDISCARD_NONREF : AVDISCARD_DEFAULT;
                feed(vid, vq, vEnd, [&] { gotPic(); });
            } else readMore();
        }
    }

    // same thread that opened it cleans it up, on its way out
    void bury() {
        platMark("clip: closing");
        dropPackets(vq);
        dropPackets(aq);
        av_frame_free(&tmp);
        swr_free(&swr);
        avcodec_free_context(&vid);
        avcodec_free_context(&aud);
        platMark("clip: decoder gone");
        close();
    }
    ~Player() {
        { std::lock_guard<std::mutex> l(m); quit = true; }
        cv.notify_all();
        if (th.joinable()) th.join();
        dropPics();
    }
};

static std::unique_ptr<Player> P;
static std::unique_ptr<Player> gOld;   // the last one, still packing its bags. one decoder at a time tho, so the next clip waits for it
static std::mutex gEar;         // the audio thread borrows P whenever it wants, so P only changes under this
static std::vector<int16_t> gTail;
static SDL_Texture* gTex = nullptr;
static int gTexW = 0, gTexH = 0;
static bool gTexOn = false;

void clipOpen(std::function<std::unique_ptr<ClipFile>()> open, int rate) {
    clipClose(false);
    gOld.reset();
    platMark("clip: new decoder");
    std::unique_ptr<Player> born(new Player);
    Player* p = born.get();
    p->opener = std::move(open);
    p->ears = rate > 0;
    if (rate > 0) p->rate = rate;
    p->stamp = SDL_GetPerformanceCounter();
    try { p->th = std::thread([p] { try { p->run(); } catch (...) { std::lock_guard<std::mutex> l(p->m); p->dead = true; } p->bury(); }); }
    catch (...) { p->dead = true; }
    std::lock_guard<std::mutex> l(gEar);
    P = std::move(born);
}
void clipClose(bool wait) {
    if (P) {
        gOld.reset();
        P->quit = true;
        {
            std::lock_guard<std::mutex> e(gEar);
            std::lock_guard<std::mutex> l(P->m);
            P->cutSound();
            P->dropPics();
            if (!P->tail.empty()) gTail.swap(P->tail);
            gOld = std::move(P);
        }
        gOld->cv.notify_all();
    }
    if (wait) gOld.reset();
    gTexOn = false;
}
void clipPause(bool p) {
    if (!P) return;
    std::lock_guard<std::mutex> l(P->m);
    if (P->paused && !p) P->scrub = false;
    P->paused = p;
}
static void aim(double sec, bool scrub) {
    if (!P) return;
    {
        std::lock_guard<std::mutex> l(P->m);
        if (P->dead) return;
        if (scrub && !P->scrub) { P->dropPics(); P->cutSound(); }
        if (scrub && P->over) P->paused = true;
        P->jump = std::max(0., P->open ? std::min(sec, P->len - (scrub ? 0 : .1)) : sec);
        P->scrub = scrub;
        P->over = false;
    }
    P->cv.notify_all();
}
void clipSeek(double sec) { aim(sec, false); }
void clipScrub(double sec) { aim(sec, true); }
ClipNow clipNow() {
    ClipNow n;
    if (!P) return n;
    std::lock_guard<std::mutex> l(P->m);
    n.state = P->dead ? CLIP_FAILED : !P->open ? CLIP_LOADING : P->over ? CLIP_ENDED : P->paused ? CLIP_PAUSED : CLIP_PLAYING;
    n.len = (float)P->len;
    n.pos = (float)std::max(0., std::min(P->over ? P->len : P->jump >= 0 ? P->jump : P->hold ? P->clk : P->hear(), P->open ? P->len : P->jump));
    n.busy = !P->dead && !P->over && (!P->open || (!P->scrub && (P->jump >= 0 || (P->hold && !P->enough()))));
    return n;
}
void clipMix(int16_t* out, int n) {
    std::lock_guard<std::mutex> e(gEar);
    for (size_t i = 0; i < gTail.size() && i < (size_t)n * 2; i++) out[i] = Player::mix(out[i], gTail[i]);
    gTail.clear();
    if (!P) return;
    {
        std::lock_guard<std::mutex> l(P->m);
        P->lat = (double)n / P->rate;
        P->take(out, n);
    }
    P->cv.notify_all();
}

static void upload(SDL_Renderer* r, const AVFrame* f) {
    if (gTex && (gTexW != f->width || gTexH != f->height)) { SDL_DestroyTexture(gTex); gTex = nullptr; }
    if (!gTexOn) {
        platMark("clip: first picture", f->height);
        // sdl thinks its 2003 n turns every video into dvd colors unless u tell it
        SDL_SetYUVConversionMode(f->color_range == AVCOL_RANGE_JPEG ? SDL_YUV_CONVERSION_JPEG
                                 : f->colorspace == AVCOL_SPC_BT709 ? SDL_YUV_CONVERSION_BT709
                                 : f->colorspace == AVCOL_SPC_SMPTE170M || f->colorspace == AVCOL_SPC_BT470BG ? SDL_YUV_CONVERSION_BT601
                                                                                                               : SDL_YUV_CONVERSION_AUTOMATIC);
    }
    if (!gTex) {
        gTex = SDL_CreateTexture(r, SDL_PIXELFORMAT_IYUV, SDL_TEXTUREACCESS_STREAMING, gTexW = f->width, gTexH = f->height);
        if (!gTex) return;
        SDL_SetTextureBlendMode(gTex, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(gTex, SDL_ScaleModeLinear);
    }
    gTexOn = !SDL_UpdateYUVTexture(gTex, nullptr, f->data[0], f->linesize[0], f->data[1], f->linesize[1], f->data[2], f->linesize[2]);
}
SDL_Texture* clipTexture(SDL_Renderer* r) {
    if (!P) return nullptr;
    AVFrame* f = nullptr;
    {
        std::lock_guard<std::mutex> l(P->m);
        if (!P->ears) {   // no speakers, so normal clock na lang. capped, or coming back from sleep skips half the clip
            double e = (double)(SDL_GetPerformanceCounter() - P->stamp) / SDL_GetPerformanceFrequency();
            P->take(nullptr, (int)std::lround(std::min(e, .1) * P->rate));
        }
        double t = P->hear();
        while ((P->jump < 0 || P->scrub) && !P->pics.empty() && (P->first || P->pics.front().t <= t)) {
            av_frame_free(&f);
            f = P->pics.front().f;
            P->seen = P->pics.front().t;
            P->pics.pop_front();
            P->first = false;
        }
        if (P->open && !P->paused && P->jump < 0 && P->vEnd && P->aEnd && P->pics.empty() && !P->left()) P->over = true;
    }
    P->cv.notify_all();
    if (f) upload(r, f);
    av_frame_free(&f);
    return gTexOn ? gTex : nullptr;
}
#endif
