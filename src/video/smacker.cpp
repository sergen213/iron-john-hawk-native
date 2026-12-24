#include "video/smacker.h"
#include "core/log.h"
#include <cstring>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}

namespace ijh::video {
namespace {
std::string av_error(int code) { char text[AV_ERROR_MAX_STRING_SIZE]{}; av_strerror(code, text, sizeof text); return text; }
struct FreePacket { void operator()(AVPacket* p) const { av_packet_free(&p); } };
struct FreeFrame { void operator()(AVFrame* p) const { av_frame_free(&p); } };
struct FreeCodec { void operator()(AVCodecContext* p) const { avcodec_free_context(&p); } };
using PacketPtr = std::unique_ptr<AVPacket, FreePacket>;
using CodecPtr = std::unique_ptr<AVCodecContext, FreeCodec>;

CodecPtr open_decoder(const AVCodecParameters& p, std::string& error) {
    const AVCodec* decoder = avcodec_find_decoder(p.codec_id);
    if (!decoder) { error = std::string("no decoder for ") + avcodec_get_name(p.codec_id); return nullptr; }
    CodecPtr c(avcodec_alloc_context3(decoder));
    avcodec_parameters_to_context(c.get(), &p);
    c->thread_count = 1;                  // no frame delay: a packet gives its picture at once
    if (const int r = avcodec_open2(c.get(), decoder, nullptr); r < 0) { error = av_error(r); return nullptr; }
    return c;
}
void append(const AVFrame& f, std::vector<int16_t>& out) {
    const size_t n = size_t(f.nb_samples) * size_t(f.ch_layout.nb_channels);
    if (f.format == AV_SAMPLE_FMT_S16) { const auto* s = reinterpret_cast<const int16_t*>(f.data[0]); out.insert(out.end(), s, s + n); }
    else if (f.format == AV_SAMPLE_FMT_U8) for (size_t i = 0; i < n; ++i) out.push_back(int16_t((f.data[0][i] - 128) << 8));
}
} // namespace

struct Smacker::Codec {
    CodecPtr context;
    std::unique_ptr<AVFrame, FreeFrame> frame{av_frame_alloc()};
    std::vector<PacketPtr> packets;       // the whole video stream; the largest film has a few megabytes
};
Smacker::Smacker() : codec_(std::make_unique<Codec>()) {}
Smacker::~Smacker() = default;
int Smacker::frames() const { return int(codec_->packets.size()); }

std::unique_ptr<Smacker> Smacker::open(const std::filesystem::path& path, std::string& error) {
    av_log_set_level(AV_LOG_FATAL);
    AVFormatContext* raw = nullptr;
    if (const int r = avformat_open_input(&raw, path.c_str(), av_find_input_format("smk"), nullptr); r < 0) { error = av_error(r); return nullptr; }
    const std::unique_ptr<AVFormatContext, void (*)(AVFormatContext*)> input(raw, [](AVFormatContext* c) { avformat_close_input(&c); });
    int picture = -1, sound = -1;
    for (unsigned i = 0; i < raw->nb_streams; ++i) {
        const auto type = raw->streams[i]->codecpar->codec_type;
        if (type == AVMEDIA_TYPE_VIDEO && picture < 0) picture = int(i);
        if (type == AVMEDIA_TYPE_AUDIO && sound < 0) sound = int(i);
    }
    if (picture < 0) { error = "no video stream"; return nullptr; }
    std::unique_ptr<Smacker> m(new Smacker);
    const AVStream& s = *raw->streams[picture];
    if (!(m->codec_->context = open_decoder(*s.codecpar, error))) return nullptr;
    m->width_ = s.codecpar->width; m->height_ = s.codecpar->height;
    if (m->width_ <= 0 || m->height_ <= 0 || m->width_ > 4096 || m->height_ > 4096) { error = "implausible size"; return nullptr; }
    m->pixels_.assign(size_t(m->width_) * size_t(m->height_), 0);
    const AVRational rate = s.r_frame_rate.num ? s.r_frame_rate : s.avg_frame_rate;
    if (rate.num > 0 && rate.den > 0) m->frame_ms_ = 1000.0 * rate.den / rate.num;
    else if (s.time_base.num > 0) m->frame_ms_ = 1000 * av_q2d(s.time_base);
    CodecPtr speaker;
    if (sound >= 0) {
        std::string why;
        speaker = open_decoder(*raw->streams[sound]->codecpar, why);
        if (!speaker) log::warn(log::Cat::Video, "{}: no sound: {}", path.filename().string(), why);
    }
    for (;;) {
        PacketPtr p(av_packet_alloc());
        const int r = av_read_frame(raw, p.get());
        if (r < 0) { if (r != AVERROR_EOF) log::warn(log::Cat::Video, "{}: {}", path.filename().string(), av_error(r)); break; }
        if (p->stream_index == picture && av_packet_make_refcounted(p.get()) == 0) m->codec_->packets.push_back(std::move(p));
        else if (speaker && p->stream_index == sound && avcodec_send_packet(speaker.get(), p.get()) == 0)
            while (avcodec_receive_frame(speaker.get(), m->codec_->frame.get()) == 0) {
                m->audio_.rate = m->codec_->frame->sample_rate; m->audio_.channels = m->codec_->frame->ch_layout.nb_channels;
                append(*m->codec_->frame, m->audio_.pcm);
            }
    }
    if (m->codec_->packets.empty()) { error = "no pictures"; return nullptr; }
    return m;
}

bool Smacker::next() {
    Codec& c = *codec_;
    palette_changed_ = false;
    if (index_ + 1 >= frames()) return false;
    ++index_;
    if (avcodec_send_packet(c.context.get(), c.packets[size_t(index_)].get()) < 0 || avcodec_receive_frame(c.context.get(), c.frame.get()) < 0) return false;
    const AVFrame& f = *c.frame;
    if (f.format != AV_PIX_FMT_PAL8 || f.width != width_ || f.height != height_) return false;
    for (int y = 0; y < height_; ++y) std::memcpy(pixels_.data() + size_t(y) * size_t(width_), f.data[0] + ptrdiff_t(y) * f.linesize[0], size_t(width_));
    std::array<uint8_t, 768> now;
    for (size_t i = 0; i < 256; ++i) {
        uint32_t v;
        std::memcpy(&v, f.data[1] + i * 4, 4);
        now[i * 3] = uint8_t(v >> 16); now[i * 3 + 1] = uint8_t(v >> 8); now[i * 3 + 2] = uint8_t(v);
    }
    palette_changed_ = index_ == 0 || now != palette_;
    palette_ = now;
    return true;
}
} // namespace ijh::video
