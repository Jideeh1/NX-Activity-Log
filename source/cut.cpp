#if defined(__SWITCH__) || defined(HAVE_FFMPEG)
#include "cut.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <mutex>
#include <numeric>
#include <thread>

static const int64_t NONE = AV_NOPTS_VALUE;
static const uint64_t FOUR_GB = 0xffffffff;
static const double HALF = 1 / 60.;

struct Free {
    void operator()(AVPacket* p) const { av_packet_free(&p); }
    void operator()(AVFrame* f) const { av_frame_free(&f); }
    void operator()(AVCodecContext* c) const { avcodec_free_context(&c); }
};
typedef std::unique_ptr<AVPacket, Free> Packet;
typedef std::unique_ptr<AVFrame, Free> Frame;

template <class T> struct Job : ClipReader {
    std::function<std::unique_ptr<ClipFile>()> opener;
    std::unique_ptr<T> before;
    std::thread th;

    // the new one buries the old one on its own thread, so the screen never waits n 2 of em never fight over the same file
    static void start(std::unique_ptr<T>& slot, T* j) {
        j->before = std::move(slot);
        slot.reset(j);
        try {
            j->th = std::thread([j] {
                j->before.reset();
                bool ok = false;
                try { ok = !j->quit && j->openFile(j->opener()) && j->run(); } catch (...) {}
                j->close();
                j->end(ok);
            });
        } catch (...) { j->end(false); }
    }
    void join() {
        quit = true;
        if (th.joinable()) th.join();
    }

    double secs(int64_t ts) const { return ts * av_q2d(fmt->streams[vi]->time_base) - t0; }
    int64_t tick(double t) const { return (int64_t)std::llround((t + t0) / av_q2d(fmt->streams[vi]->time_base)); }
    Packet next() {
        Packet p(av_packet_alloc());
        if (!p || av_read_frame(fmt, p.get()) < 0) p.reset();
        return p;
    }
    // seeks go by when a frame SHOWS, the index by when it gets decoded. b frames put a gap between those, so 2nd try adds it
    Packet land(int64_t dts) {
        Packet p;
        for (int64_t ask = dts, i = 0; i < 2 && (!p || p->dts < dts); i++) {
            if (av_seek_frame(fmt, vi, ask, AVSEEK_FLAG_BACKWARD) < 0 || !(p = next())) return p;
            ask = dts + p->pts - p->dts;
        }
        while (p && (p->stream_index != vi || p->dts < dts)) p = next();
        return p;
    }
};

struct Film : Job<Film> {
    struct Stretch { int64_t key; bool hidden; int a, b; };

    int w = 0, h = 0;
    double at = 0;
    bool still = false;
    std::atomic<int> count{0};
    std::mutex m;
    std::vector<std::vector<uint8_t>> pix;

    ~Film() { join(); }
    void end(bool) {}
    double when(int i) const { return still ? at : i; }

    static void shrink(const uint8_t* s, int pitch, int sw, int sh, int w, int h, std::vector<float>& out) {
        struct Span { int a, b; uint64_t l, r; };
        std::vector<Span> c(w);
        for (int x = 0; x < w; x++) {
            int64_t l = (int64_t)x * sw, r = l + sw;
            int a = (int)(l / w), b = (int)((r - 1) / w);
            c[x] = a == b ? Span{a, b, (uint64_t)sw, 0} : Span{a, b, (uint64_t)((a + 1) * (int64_t)w - l), (uint64_t)(r - b * (int64_t)w)};
        }
        std::vector<uint64_t> sum(w);
        out.resize((size_t)w * h);
        for (int i = 0; i < h; i++) {
            std::fill(sum.begin(), sum.end(), 0);
            int64_t top = (int64_t)i * sh, bot = top + sh;
            for (int64_t y = top / h; y * h < bot; y++) {
                const uint8_t* p = s + y * pitch;
                uint64_t much = std::min((y + 1) * h, bot) - std::max(y * h, top);
                for (int x = 0; x < w; x++) {
                    const Span& q = c[x];
                    uint32_t mid = 0;
                    for (int k = q.a + 1; k < q.b; k++) mid += p[k];
                    sum[x] += much * (p[q.a] * q.l + p[q.b] * q.r + mid * (uint64_t)w);
                }
            }
            for (int x = 0; x < w; x++) out[(size_t)i * w + x] = (float)sum[x] / ((float)sw * sh);
        }
    }
    void keep(int i, const AVFrame* f) {
        if (f->format != AV_PIX_FMT_YUV420P && f->format != AV_PIX_FMT_YUVJ420P) return;
        std::vector<float> c[3];
        for (int k = 0; k < 3; k++) shrink(f->data[k], f->linesize[k], k ? (f->width + 1) / 2 : f->width, k ? (f->height + 1) / 2 : f->height, w, h, c[k]);
        bool full = f->color_range == AVCOL_RANGE_JPEG || f->format == AV_PIX_FMT_YUVJ420P;
        bool sd = f->colorspace == AVCOL_SPC_SMPTE170M || f->colorspace == AVCOL_SPC_BT470BG || (f->colorspace == AVCOL_SPC_UNSPECIFIED && f->height <= 576);
        const float kr = sd ? .299f : .2126f, kb = sd ? .114f : .0722f, kg = 1 - kr - kb;
        const float low = full ? 0.f : 16.f, ys = full ? 1.f : 255 / 219.f, cs = full ? 2.f : 2 * 255 / 224.f;
        auto to8 = [](float v) { return (uint8_t)std::max(0.f, std::min(255.f, v + .5f)); };
        std::vector<uint8_t> o((size_t)w * h * 4, 255);
        for (size_t k = 0; k < c[0].size(); k++) {
            float y = (c[0][k] - low) * ys, u = (c[1][k] - 128) * cs * (1 - kb), v = (c[2][k] - 128) * cs * (1 - kr);
            o[k * 4] = to8(y + v);
            o[k * 4 + 1] = to8(y - (u * kb + v * kr) / kg);
            o[k * 4 + 2] = to8(y + u);
        }
        std::lock_guard<std::mutex> l(m);
        if ((size_t)i < pix.size()) pix[i] = std::move(o);
    }

    bool run() {
        AVStream* s = fmt->streams[vi];
        if (ai >= 0) fmt->streams[ai]->discard = AVDISCARD_ALL;
        int n = still ? 1 : std::max(1, (int)std::ceil(std::min(600., (double)fmt->duration / AV_TIME_BASE) - HALF));
        std::vector<Stretch> todo;
        int64_t key = NONE;
        bool hidden = false;
        for (int i = 0, e = 0, all = avformat_index_get_entries_count(s); i < n; i++) {
            for (; e < all; e++) {
                const AVIndexEntry* x = avformat_index_get_entry(s, e);
                if (key != NONE && x->timestamp > tick(when(i) + (secs(key) < when(i) - 4 * HALF ? 4 : 1) * HALF)) break;
                if (x->flags & AVINDEX_KEYFRAME) { key = x->timestamp; hidden = x->flags & AVINDEX_DISCARD_FRAME; }
            }
            if (key == NONE) return false;
            if (todo.empty() || todo.back().key != key) todo.push_back(Stretch{key, hidden, i, i});
            todo.back().b = i;
        }
        auto alone = [&](const Stretch& x) { return x.a == x.b && !x.hidden && when(x.a) - secs(x.key) < (still ? 4 * HALF : 1); };
        auto far = [&](const Stretch& x) { return std::max(0., std::max(x.a - at, at - x.b - 1)); };
        std::stable_sort(todo.begin(), todo.end(), [&](const Stretch& a, const Stretch& b) { return far(a) < far(b); });
        {
            std::lock_guard<std::mutex> l(m);
            if (quit) return false;
            pix.resize(n);
        }
        count = n;

        std::unique_ptr<AVCodecContext, Free> c(codec(vi, std::all_of(todo.begin(), todo.end(), alone) ? 1 : 2));
        Frame f(av_frame_alloc()), last(av_frame_alloc());
        if (!c || !f || !last) return false;
        for (auto& x : todo) {
            Packet p = land(x.key);
            avcodec_flush_buffers(c.get());
            av_frame_unref(last.get());
            const bool one = alone(x);
            c->skip_loop_filter = !still && x.b - x.a < 4 ? AVDISCARD_ALL : AVDISCARD_DEFAULT;
            for (int i = x.a; i <= x.b; p = next()) {
                if (quit) return false;
                c->skip_frame = p && !one && secs(p->pts) < when(i) - HALF ? AVDISCARD_NONREF : AVDISCARD_DEFAULT;
                avcodec_send_packet(c.get(), p.get());
                if (p && one) avcodec_send_packet(c.get(), nullptr);
                while (avcodec_receive_frame(c.get(), f.get()) >= 0) {
                    while (i <= x.b && (one || secs(f->best_effort_timestamp) >= when(i) - HALF)) keep(i++, f.get());
                    av_frame_unref(last.get());
                    av_frame_move_ref(last.get(), f.get());
                }
                if (p && !one) continue;
                while (i <= x.b && last->data[0]) keep(i++, last.get());
                break;
            }
        }
        return true;
    }
};

struct Boxes {
    std::vector<uint8_t> b;
    void num(int bytes, uint64_t v) { while (bytes--) b.push_back((uint8_t)(v >> bytes * 8)); }
    void raw(const void* p, size_t n) { b.insert(b.end(), (const uint8_t*)p, (const uint8_t*)p + n); }
    void zero(size_t n) { b.resize(b.size() + n); }
    void fix(size_t at, uint64_t v) { for (int i = 0; i < 4; i++) b[at + i] = (uint8_t)(v >> (24 - i * 8)); }
    template <class F> void box(const char* id, F in) {
        size_t at = b.size();
        num(4, 0);
        raw(id, 4);
        in();
        fix(at, b.size() - at);
    }
    template <class F> void full(const char* id, uint32_t flags, F in) { box(id, [&] { num(4, flags); in(); }); }
    template <class F> void runs(const char* id, size_t n, F value) {
        full(id, 0, [&] {
            size_t at = b.size(), cnt = 0;
            num(4, 0);
            for (size_t i = 0, j = 0; i < n; i = j, cnt++) {
                int64_t v = value(i);
                while (j < n && value(j) == v) j++;
                num(4, j - i);
                num(4, v);
            }
            fix(at, cnt);
        });
    }
};

struct CutTrack {
    struct Sample { int64_t dts, pts; uint64_t at; uint32_t size; bool key; };

    AVStream* s = nullptr;
    std::vector<Sample> v;
    int64_t tail = 0;
    int64_t wait = 0, begin = 0, end = 0;

    int64_t scale() const { return s->time_base.den; }
    int64_t blank(int64_t movie) const { return av_rescale(wait, movie, scale()); }
    int64_t shown(int64_t movie) const { return av_rescale_rnd(end - begin, movie, scale(), AV_ROUND_DOWN); }
    int64_t step(size_t i) const { return i + 1 < v.size() ? v[i + 1].dts - v[i].dts : tail; }
    int64_t over() const {
        int64_t t = NONE;
        for (size_t i = 0; i < v.size(); i++) t = std::max(t, v[i].pts + step(i));
        return t;
    }

    void write(Boxes& b, int id, int64_t movie) const {
        const AVCodecParameters* c = s->codecpar;
        const bool pic = c->codec_type == AVMEDIA_TYPE_VIDEO;
        int64_t early = INT64_MAX, late = 0, total = 0, bytes = 0;
        for (size_t i = 0; i < v.size(); i++) {
            early = std::min(early, v[i].pts - v[i].dts);
            late = std::max(late, v[i].pts - v[i].dts);
            total += step(i);
            bytes += v[i].size;
        }
        const int64_t skip = begin - v[0].dts - early;
        auto matrix = [&] { for (uint32_t x : {0x10000u, 0u, 0u, 0u, 0x10000u, 0u, 0u, 0u, 0x40000000u}) b.num(4, x); };
        b.box("trak", [&] {
            b.full("tkhd", 3, [&] {
                b.zero(8);
                b.num(4, id);
                b.zero(4);
                b.num(4, blank(movie) + shown(movie));
                b.zero(10);
                b.num(2, pic ? 0 : 1);
                b.num(2, pic ? 0 : 0x100);
                b.zero(2);
                matrix();
                b.num(4, pic ? (uint32_t)c->width << 16 : 0);
                b.num(4, pic ? (uint32_t)c->height << 16 : 0);
            });
            if (wait || skip || end - begin != total) b.box("edts", [&] {
                b.full("elst", 0, [&] {
                    b.num(4, wait ? 2 : 1);
                    if (wait) { b.num(4, blank(movie)); b.num(4, 0xffffffff); b.num(4, 0x10000); }
                    b.num(4, shown(movie));
                    b.num(4, skip);
                    b.num(4, 0x10000);
                });
            });
            b.box("mdia", [&] {
                b.full("mdhd", 0, [&] { b.zero(8); b.num(4, scale()); b.num(4, total); b.num(4, 0x55c40000); });
                b.full("hdlr", 0, [&] {
                    b.zero(4);
                    b.raw(pic ? "vide" : "soun", 4);
                    b.zero(12);
                    b.raw(pic ? "VideoHandler" : "SoundHandler", 13);
                });
                b.box("minf", [&] {
                    if (pic) b.full("vmhd", 1, [&] { b.zero(8); });
                    else b.full("smhd", 0, [&] { b.zero(4); });
                    b.box("dinf", [&] { b.full("dref", 0, [&] { b.num(4, 1); b.full("url ", 1, [] {}); }); });
                    b.box("stbl", [&] {
                        b.full("stsd", 0, [&] { b.num(4, 1); if (pic) picture(b, c); else sound(b, c, id, (uint32_t)av_rescale(bytes * 8, scale(), std::max<int64_t>(1, total))); });
                        b.runs("stts", v.size(), [&](size_t i) { return step(i); });
                        if (late > early) b.runs("ctts", v.size(), [&](size_t i) { return v[i].pts - v[i].dts - early; });
                        places(b);
                    });
                });
            });
        });
    }
    static void picture(Boxes& b, const AVCodecParameters* c) {
        b.box("avc1", [&] {
            b.zero(6);
            b.num(2, 1);
            b.zero(16);
            b.num(2, c->width);
            b.num(2, c->height);
            b.num(4, 0x480000);
            b.num(4, 0x480000);
            b.zero(4);
            b.num(2, 1);
            b.zero(32);
            b.num(4, 0x18ffff);
            b.box("avcC", [&] { b.raw(c->extradata, c->extradata_size); });
            if (c->color_primaries != AVCOL_PRI_UNSPECIFIED || c->color_trc != AVCOL_TRC_UNSPECIFIED || c->color_space != AVCOL_SPC_UNSPECIFIED || c->color_range == AVCOL_RANGE_JPEG)
                b.box("colr", [&] {
                    b.raw("nclx", 4);
                    b.num(2, c->color_primaries);
                    b.num(2, c->color_trc);
                    b.num(2, c->color_space);
                    b.num(1, c->color_range == AVCOL_RANGE_JPEG ? 0x80 : 0);
                });
        });
    }
    static void sound(Boxes& b, const AVCodecParameters* c, int id, uint32_t bits) {
        const int n = c->extradata_size;
        auto part = [&](int tag, int size) { b.num(1, tag); b.num(4, 0x80808000 | size); };
        b.box("mp4a", [&] {
            b.zero(6);
            b.num(2, 1);
            b.zero(8);
            b.num(2, c->ch_layout.nb_channels);
            b.num(2, 16);
            b.zero(4);
            b.num(2, c->sample_rate);
            b.zero(2);
            b.full("esds", 0, [&] {
                part(3, 32 + n);
                b.num(2, id);
                b.num(1, 0);
                part(4, 18 + n);
                b.num(2, 0x4015);
                b.zero(3);
                b.num(4, bits);
                b.num(4, bits);
                part(5, n);
                b.raw(c->extradata, n);
                part(6, 1);
                b.num(1, 2);
            });
        });
    }
    void places(Boxes& b) const {
        std::vector<uint64_t> at;
        std::vector<uint32_t> cnt;
        size_t big = 0, keys = 0;
        for (size_t i = 0; i < v.size(); i++) {
            if (!i || v[i].at != v[i - 1].at + v[i - 1].size || big + v[i].size > 1 << 20) { at.push_back(v[i].at); cnt.push_back(0); big = 0; }
            big += v[i].size;
            cnt.back()++;
            keys += v[i].key;
        }
        if (keys < v.size()) b.full("stss", 0, [&] { b.num(4, keys); for (size_t i = 0; i < v.size(); i++) if (v[i].key) b.num(4, i + 1); });
        b.full("stsc", 0, [&] {
            size_t n = b.b.size(), rows = 0;
            b.num(4, 0);
            for (size_t i = 0; i < cnt.size(); i++) if (!i || cnt[i] != cnt[i - 1]) { b.num(4, i + 1); b.num(4, cnt[i]); b.num(4, 1); rows++; }
            b.fix(n, rows);
        });
        b.full("stsz", 0, [&] { b.num(4, 0); b.num(4, v.size()); for (auto& x : v) b.num(4, x.size); });
        const bool wide = at.back() > FOUR_GB;
        b.full(wide ? "co64" : "stco", 0, [&] { b.num(4, at.size()); for (uint64_t x : at) b.num(wide ? 8 : 4, x); });
    }
};

struct NewFile {
    std::string tmp;
    std::vector<char> buf;
    FILE* f;
    uint64_t at = 0;

    explicit NewFile(const std::string& p) : tmp(p), buf(1 << 18), f(fopen(p.c_str(), "wb")) { if (f) setvbuf(f, buf.data(), _IOFBF, buf.size()); }
    ~NewFile() {
        const int e = errno;
        if (f) fclose(f);
        if (!tmp.empty()) remove(tmp.c_str());
        errno = e;
    }
    bool put(const void* p, size_t n) {
        at += n;
        return f && fwrite(p, 1, n, f) == n;
    }
    bool put(const Boxes& b) { return put(b.b.data(), b.b.size()); }
    bool finish(const std::string& path) {
        FILE* x = f;
        f = nullptr;
        if (fclose(x)) return false;
        remove(path.c_str());
        if (rename(tmp.c_str(), path.c_str())) return false;
        tmp.clear();
        return true;
    }
};

struct Cutter : Job<Cutter> {
    double from = 0, to = 0;
    std::string path;
    std::atomic<int> state{CUT_BUSY};
    std::atomic<float> part{0};
    std::atomic<double> len{0};
    const char* step = "opening the clip";
    int err = 0;

    ~Cutter() { join(); }
    void end(bool ok) {
        int b = CUT_BUSY;
        if (!state.compare_exchange_strong(b, ok ? CUT_DONE : CUT_FAILED) && ok) remove(path.c_str());
    }

    bool snap(double t, int64_t& best, int64_t& last) {
        AVStream* s = fmt->streams[vi];
        const int n = avformat_index_get_entries_count(s);
        if (!n) return false;
        const int64_t want = (int64_t)std::ceil((t - HALF + t0) / av_q2d(s->time_base) - .01), final = avformat_index_get_entry(s, n - 1)->timestamp;
        if (av_seek_frame(fmt, vi, std::min(want, final) - s->time_base.den / 2, AVSEEK_FLAG_BACKWARD | AVSEEK_FLAG_ANY) < 0) return false;
        int64_t got = NONE;
        while (Packet p = next()) {
            if (p->stream_index != vi) continue;
            got = p->dts;
            if (p->flags & AV_PKT_FLAG_DISCARD) continue;
            last = std::max(last, p->pts);
            if (p->pts >= want && (best == NONE || p->pts < best)) best = p->pts;
            if (best != NONE && p->dts >= best) return true;
        }
        return got >= final;
    }
    static bool keep(NewFile& out, CutTrack& t, const AVPacket* p) {
        if (p->dts == NONE || p->pts == NONE || p->flags & AV_PKT_FLAG_CORRUPT || (!t.v.empty() && p->dts < t.v.back().dts)) return false;
        const AVIndexEntry* x = avformat_index_get_entry_from_timestamp(t.s, p->dts, AVSEEK_FLAG_BACKWARD | AVSEEK_FLAG_ANY);
        t.v.push_back(CutTrack::Sample{p->dts, p->pts, out.at, (uint32_t)p->size, x && x->flags & AVINDEX_KEYFRAME});
        t.tail = p->duration > 0 ? p->duration : t.scale() / 30;
        return out.put(p->data, p->size);
    }

    bool run() {
        errno = 0;
        const bool ok = work();
        err = errno;
        return ok;
    }
    bool work() {
        step = "checking the format";
        AVStream *v = fmt->streams[vi], *a = ai < 0 ? nullptr : fmt->streams[ai];
        if (v->codecpar->codec_id != AV_CODEC_ID_H264 || v->codecpar->extradata_size < 7 || v->codecpar->extradata[0] != 1) return false;
        if (a && (a->codecpar->codec_id != AV_CODEC_ID_AAC || a->codecpar->extradata_size < 2 || a->codecpar->extradata_size > 64)) return false;
        from = std::max(from, 0.);
        to = std::min(to, fmt->duration > 0 ? (double)fmt->duration / AV_TIME_BASE : 86400.);
        if (!(from < to)) return false;

        step = "finding the frames";
        if (a) a->discard = AVDISCARD_ALL;
        int64_t last = NONE, first = NONE, stop = NONE;
        if (!snap(from, first, last) || !snap(to, stop, last) || fmt->pb->error) return false;
        if (first == NONE) first = last;
        if (first == NONE) return false;

        // windows acts like edit lists dont exist n plays the hidden start too. so when a full picture sits 2 frames away or less, start on that n hide nothing,
        // the 1st sound packet just gets a weird length like the console does. no luck? then sound comes along from the key frame, kundi sira ang sync dun
        const int64_t two = v->time_base.den / 15 + 1;
        Packet full;
        int64_t key = NONE;
        for (int i = avformat_index_get_entries_count(v); i--;) {
            const AVIndexEntry* x = avformat_index_get_entry(v, i);
            if (!(x->flags & AVINDEX_KEYFRAME) || x->timestamp > std::max(first, tick(from)) + two) continue;
            Packet p = land(key = x->timestamp);
            if (!p || p->dts != key || p->pts == NONE) return false;
            const bool enough = p->pts <= first;
            const bool fits = std::llabs(p->pts - tick(from)) <= two && !(p->flags & AV_PKT_FLAG_DISCARD) && (stop == NONE || p->pts < stop);
            if (fits && (!full || std::llabs(p->pts - first) < std::llabs(full->pts - first))) full = std::move(p);
            if (enough) break;
        }
        if (key == NONE) return false;
        if (full) { first = full->pts; key = full->dts; }

        auto whole = [](AVStream* s, int64_t at) { int n = avformat_index_get_entries_count(s); return !n || at >= avformat_index_get_entry(s, n - 1)->timestamp; };
        auto over = [](AVStream* s) { return s->start_time == NONE || s->duration <= 0 ? INT64_MAX / 2 : s->start_time + std::min(s->duration, INT64_MAX / 4); };
        auto near = [&](int64_t x, double t) { return std::llabs(x - tick(t)) <= v->time_base.den / 30 + 1 ? x : tick(t); };
        const int64_t zero = full ? first : near(first, from), fin = near(stop != NONE ? stop : over(v), to);
        CutTrack pics, snd;
        pics.s = v;
        pics.begin = first;
        pics.wait = std::max<int64_t>(0, first - zero);
        if (a) {
            snd.s = a;
            int64_t z = av_rescale_q(zero, v->time_base, a->time_base);
            snd.begin = a->start_time == NONE ? z : std::max(z, a->start_time);
            snd.wait = snd.begin - z;
            snd.end = std::min(over(a), av_rescale_q(fin, v->time_base, a->time_base));
            if (snd.end <= snd.begin) a = nullptr;
        }

        step = "making the file";
        NewFile out(path + ".tmp");
        Boxes b;
        b.box("ftyp", [&] { b.raw("isom\0\0\2\0isomiso2avc1mp41", 24); });
        const size_t front = b.b.size();
        const AVIndexEntry *v0 = avformat_index_get_entry(v, 0), *a0 = a ? avformat_index_get_entry(a, 0) : nullptr;
        const double all = avformat_index_get_entries_count(v) + (a ? avformat_index_get_entries_count(a) : 0), share = (double)(fin - key) / std::max<int64_t>(1, over(v) - v0->timestamp);
        b.box("free", [&] { b.zero(4096 + (size_t)(24 * all * std::max(0., std::min(1., share)))); });
        const size_t mdat = b.b.size();
        b.num(4, 0);
        b.raw("mdat", 4);
        if (!out.put(b)) return false;

        int64_t early = 0, back = key;
        if (a) {
            a->discard = AVDISCARD_DEFAULT;
            early = full ? snd.begin : std::min(snd.begin, av_rescale_q(key, v->time_base, a->time_base));
            back = key - (int64_t)v->time_base.den * 4096 / std::max(8000, a->codecpar->sample_rate);
        }
        if (a0 && back < v0->timestamp && av_compare_ts(a0->timestamp, a->time_base, v0->timestamp, v->time_base) < 0) av_seek_frame(fmt, ai, a0->timestamp, AVSEEK_FLAG_BACKWARD);
        else av_seek_frame(fmt, vi, back, AVSEEK_FLAG_BACKWARD);
        std::vector<Packet> held;
        Packet lead;
        bool vEnd = false, aEnd = !a || whole(a, NONE);
        int64_t start = NONE;
        step = "copying";
        while (!vEnd || !aEnd) {
            Packet p = next();
            if (!p) step = "reading the clip";
            if (!p || quit) return false;
            if (p->stream_index == vi) {
                if (vEnd) continue;
                if (start == NONE) start = p->dts;
                part = (float)std::min(1., std::max(0., (double)(p->dts - start) / std::max<int64_t>(1, fin - start)));
                if (p->dts < key) continue;
                vEnd = whole(v, p->dts);
                if (!pics.v.empty() && held.empty()) pics.tail = p->dts - pics.v.back().dts;
                if (stop != NONE && p->pts >= stop) {
                    vEnd |= p->dts >= stop;
                    held.push_back(std::move(p));
                    if (held.size() > 32) return false;
                    continue;
                }
                for (auto& q : held) if (!keep(out, pics, q.get())) return false;
                held.clear();
                if (!keep(out, pics, p.get())) return false;
            } else if (p->stream_index == ai) {
                if (aEnd) continue;
                aEnd = p->pts >= snd.end || whole(a, p->dts);
                if (!snd.v.empty()) snd.tail = p->dts - snd.v.back().dts;
                if (p->pts >= snd.end) continue;
                if (p->pts + (full ? p->duration / 2 : p->duration) <= early) lead = std::move(p);
                else {
                    if (lead && !full && p->pts + p->duration > snd.begin && !keep(out, snd, lead.get())) return false;
                    lead.reset();
                    if (!keep(out, snd, p.get())) return false;
                }
            }
        }

        step = "wrapping it up";
        pics.end = std::min(fin, pics.over());
        if (pics.end <= first) return false;
        snd.end = std::min(snd.end, snd.over());
        if (!snd.v.empty() && snd.v[0].pts > snd.begin) { snd.wait += snd.v[0].pts - snd.begin; snd.begin = snd.v[0].pts; }
        if (full && pics.end > pics.v.back().pts) pics.tail = std::min(pics.tail, pics.end - pics.v.back().pts);
        if (full && !snd.v.empty() && snd.wait < snd.step(0)) {
            snd.v[0].dts = snd.v[0].pts = snd.begin -= snd.wait;
            snd.wait = 0;
            snd.tail = snd.end - snd.v.back().pts;
        }
        const bool ears = !snd.v.empty() && snd.end > snd.begin;
        int64_t movie = pics.scale();
        if (ears) movie = movie / std::gcd(movie, snd.scale()) * snd.scale();
        auto length = [&] { return std::max(pics.blank(movie) + pics.shown(movie), ears ? snd.blank(movie) + snd.shown(movie) : 0); };
        if (std::max(movie, length()) > INT32_MAX) movie = std::max(pics.scale(), ears ? snd.scale() : 0);
        if (length() > INT32_MAX) return false;

        const uint64_t size = out.at - mdat;
        Boxes moov;
        moov.box("moov", [&] {
            moov.full("mvhd", 0, [&] {
                moov.zero(8);
                moov.num(4, movie);
                moov.num(4, length());
                moov.num(4, 0x10000);
                moov.num(2, 0x100);
                moov.zero(10);
                for (uint32_t x : {0x10000u, 0u, 0u, 0u, 0x10000u, 0u, 0u, 0u, 0x40000000u}) moov.num(4, x);
                moov.zero(24);
                moov.num(4, ears ? 3 : 2);
            });
            pics.write(moov, 1, movie);
            if (ears) snd.write(moov, 2, movie);
        });
        const bool wide = size > FOUR_GB;
        const size_t room = mdat - front - (wide ? 8 : 0);
        Boxes head;
        if (moov.b.size() + 8 <= room) head = std::move(moov);
        else if (!out.put(moov)) return false;
        head.box("free", [&] { head.zero(room - head.b.size()); });
        head.num(4, wide ? 1 : size);
        head.raw("mdat", 4);
        if (wide) head.num(8, size + 8);
        if (fseek(out.f, (long)front, SEEK_SET) || !out.put(head)) return false;
        len = (double)length() / movie;
        return !quit && out.finish(path);
    }
};

static std::unique_ptr<Film> F;
static std::unique_ptr<Cutter> C;
static std::vector<SDL_Texture*> gFilm;
static Uint32 gSince = 0;
static int gUp = 0;

void filmOpen(std::function<std::unique_ptr<ClipFile>()> open, int w, int h, double at) {
    filmClose(false);
    if (w <= 0 || h <= 0) return;
    Film* f = new Film;
    f->opener = std::move(open);
    f->w = w;
    f->h = h;
    f->at = at;
    Film::start(F, f);
}
void filmClose(bool wait) {
    for (auto t : gFilm) if (t) SDL_DestroyTexture(t);
    gFilm.clear();
    if (!F) return;
    F->quit = true;
    {
        std::lock_guard<std::mutex> l(F->m);
        F->pix.clear();
    }
    if (wait) F.reset();
}
int filmCount() { return F && !F->quit ? F->count.load() : 0; }
SDL_Texture* filmTexture(SDL_Renderer* r, int i) {
    if (i < 0 || i >= filmCount()) return nullptr;
    if ((size_t)i < gFilm.size() && gFilm[i]) return gFilm[i];
    Uint32 now = SDL_GetTicks();
    if (now - gSince >= 10) { gSince = now; gUp = 0; }
    if (gUp >= 2) return nullptr;
    std::vector<uint8_t>& p = F->pix[i];
    {
        std::lock_guard<std::mutex> l(F->m);
        if (p.empty()) return nullptr;
    }
    gUp++;
    SDL_Texture* t = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, F->w, F->h);
    if (!t) return nullptr;
    SDL_UpdateTexture(t, nullptr, p.data(), F->w * 4);
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
    std::vector<uint8_t>().swap(p);
    gFilm.resize(F->count);
    return gFilm[i] = t;
}
SDL_Surface* filmStill(std::function<std::unique_ptr<ClipFile>()> open, double sec, int w, int h) {
    if (w <= 0 || h <= 0) return nullptr;
    Film f;
    f.w = w;
    f.h = h;
    f.at = std::max(0., sec);
    f.still = true;
    try { if (f.openFile(open())) f.run(); } catch (...) {}
    SDL_Surface* s = f.pix.empty() || f.pix[0].empty() ? nullptr : SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_RGBA32);
    for (int y = 0; s && y < h; y++) memcpy((Uint8*)s->pixels + y * s->pitch, &f.pix[0][(size_t)y * w * 4], (size_t)w * 4);
    return s;
}

void cutStart(std::function<std::unique_ptr<ClipFile>()> open, double from, double to, const std::string& path) {
    cutStop(false);
    Cutter* c = new Cutter;
    c->opener = std::move(open);
    c->from = from;
    c->to = to;
    c->path = path;
    Cutter::start(C, c);
}
CutNow cutNow() {
    CutNow n;
    if (!C || (n.state = C->state) == CUT_IDLE) return n;
    n.part = n.state == CUT_DONE ? 1 : C->part.load();
    n.len = C->len;
    return n;
}
std::string cutWhy() {
    if (!C || C->state != CUT_FAILED) return "";
    return std::string(" at ") + C->step + (C->err ? ", errno " + std::to_string(C->err) : "");
}
bool cutStop(bool wait) {
    if (!C) return false;
    const bool done = C->state.exchange(CUT_IDLE) == CUT_DONE;
    C->quit = true;
    if (wait) C.reset();
    return done;
}

i64 civilDays(int y, int m, int d) {
    y -= m <= 2;
    i64 era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400), doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (i64)doe - 719468;
}
static std::string cutName(const CutFile& c) {
    time_t t = (time_t)c.t;
    char s[128] = "";
    if (const tm* d = gmtime(&t)) snprintf(s, sizeof(s), "%04d%02d%02d%02d%02d%02d_%016llX_%d.mp4", d->tm_year + 1900, d->tm_mon + 1, d->tm_mday, d->tm_hour, d->tm_min, d->tm_sec, (unsigned long long)c.app, c.n);
    return s;
}
bool cutRead(const std::string& dir, const std::string& path, CutFile& c) {
    int y, mo, d, h, mi, s, n;
    unsigned long long app;
    if (path.compare(0, dir.size(), dir) || sscanf(path.c_str() + dir.size(), "%4d%2d%2d%2d%2d%2d_%16llX_%9d", &y, &mo, &d, &h, &mi, &s, &app, &n) != 8) return false;
    CutFile f;
    f.t = civilDays(y, mo, d) * 86400 + h * 3600 + mi * 60 + s;
    f.app = app;
    f.n = n;
    if (n < 1 || path != dir + cutName(f)) return false;
    c = f;
    return true;
}
bool cutHalf(const std::string& dir, const std::string& path) {
    CutFile c;
    return path.size() > 4 && !path.compare(path.size() - 4, 4, ".tmp") && cutRead(dir, path.substr(0, path.size() - 4), c);
}
CutFile cutFree(const std::string& dir, CutFile c) {
    c.n = 1;
    for (FILE* f; c.n < 9999 && (f = fopen((dir + cutName(c)).c_str(), "rb")); c.n++) fclose(f);
    return c;
}
AlbumShot cutShot(const std::string& dir, const CutFile& c) {
    AlbumShot s;
    s.t = c.t;
    s.video = true;
    s.path = dir + cutName(c);
    memcpy(s.id, &c.t, 8);
    memcpy(s.id + 8, &c.app, 8);
    memcpy(s.id + 16, &c.n, 4);
    memcpy(s.id + 24, "our cut", 8);
    return s;
}
void cutList(std::vector<AlbumShot>& v, const std::string& dir, u64v app, const std::set<std::string>& paths) {
    std::vector<CutFile> all;
    CutFile c;
    for (auto& p : paths) if (cutRead(dir, p, c) && c.app == app) all.push_back(c);
    std::sort(all.begin(), all.end(), [](const CutFile& a, const CutFile& b) { return a.n < b.n; });
    for (auto& x : all) v.push_back(cutShot(dir, x));
    std::stable_sort(v.begin(), v.end(), [](const AlbumShot& a, const AlbumShot& b) { return a.t > b.t; });
}

struct PathFile : ClipFile {
    FILE* f;
    int64_t n = 0;

    explicit PathFile(const std::string& p) : f(fopen(p.c_str(), "rb")) {
        if (!f) return;
        setvbuf(f, nullptr, _IONBF, 0);
        if (!fseek(f, 0, SEEK_END)) n = ftell(f);
    }
    ~PathFile() override { if (f) fclose(f); }
    int64_t size() override { return n; }
    bool read(int64_t off, void* out, size_t k) override { return f && !fseek(f, (long)off, SEEK_SET) && fread(out, 1, k, f) == k; }
};
std::unique_ptr<ClipFile> cutOpen(const std::string& path) { return std::unique_ptr<ClipFile>(new PathFile(path)); }

float mp4Seconds(ClipFile& f) {
    auto be = [](const uint8_t* p) { return (uint64_t)p[0] << 24 | (uint64_t)p[1] << 16 | (uint64_t)p[2] << 8 | (uint64_t)p[3]; };
    uint64_t p = 0, end = (uint64_t)std::max<int64_t>(0, f.size());
    for (int hop = 0; hop < 64 && p < end && end - p >= 8; hop++) {
        uint8_t h[16], b[32];
        if (!f.read(p, h, 8)) return 0;
        uint64_t n = be(h), head = 8;
        if (n == 1) {
            if (end - p < 16 || !f.read(p + 8, h + 8, 8)) return 0;
            n = be(h + 8) << 32 | be(h + 12);
            head = 16;
        } else if (!n) n = end - p;
        if (n < head || n > end - p) return 0;
        if (!memcmp(h + 4, "moov", 4)) { end = p + n; p += head; continue; }
        if (!memcmp(h + 4, "mvhd", 4)) {
            if (n - head < 32 || !f.read(p + head, b, 32)) return 0;
            uint64_t scale = b[0] ? be(b + 20) : be(b + 12), len = b[0] ? be(b + 24) << 32 | be(b + 28) : be(b + 16);
            return scale && len / scale < 3600 ? (float)((double)len / (double)scale) : 0;
        }
        p += n;
    }
    return 0;
}
#endif
