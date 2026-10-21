/// @file pipewire_stream.cc
/// @brief PipeWire video streams through a dlopen'd libpipewire
/// (pipewire_stream.hh).
///
/// The headers are used for their types and the SPA pod builder (all
/// inline); every library function goes through the table below, filled by
/// dlsym, so a desktop without PipeWire loads the program and hears why
/// capture is unavailable instead of failing at the dynamic linker.

#include "pipewire_stream.hh"

#include "logger/log.hpp"

#include <cstdint>
#include <pipewire/pipewire.h>
#include <spa/buffer/meta.h>
#include <spa/param/buffers.h>
#include <spa/param/format-utils.h>
#include <spa/param/video/format-utils.h>
#include <spa/param/video/raw-utils.h>
#include <spa/pod/builder.h>

#include <dlfcn.h>
#include <unistd.h>

#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>

namespace Kaiwa::Platform::PipeWire
{

namespace
{
/// libpipewire's entry points, by name.
struct Api
{
    void *handle = nullptr;
    decltype(&pw_init) init = nullptr;
    decltype(&pw_thread_loop_new) threadLoopNew = nullptr;
    decltype(&pw_thread_loop_get_loop) threadLoopGetLoop = nullptr;
    decltype(&pw_thread_loop_start) threadLoopStart = nullptr;
    decltype(&pw_thread_loop_stop) threadLoopStop = nullptr;
    decltype(&pw_thread_loop_lock) threadLoopLock = nullptr;
    decltype(&pw_thread_loop_unlock) threadLoopUnlock = nullptr;
    decltype(&pw_thread_loop_destroy) threadLoopDestroy = nullptr;
    decltype(&pw_context_new) contextNew = nullptr;
    decltype(&pw_context_connect_fd) contextConnectFd = nullptr;
    decltype(&pw_context_destroy) contextDestroy = nullptr;
    decltype(&pw_core_disconnect) coreDisconnect = nullptr;
    decltype(&pw_properties_new) propertiesNew = nullptr;
    decltype(&pw_stream_new) streamNew = nullptr;
    decltype(&pw_stream_add_listener) streamAddListener = nullptr;
    decltype(&pw_stream_connect) streamConnect = nullptr;
    decltype(&pw_stream_update_params) streamUpdateParams = nullptr;
    decltype(&pw_stream_dequeue_buffer) streamDequeueBuffer = nullptr;
    decltype(&pw_stream_queue_buffer) streamQueueBuffer = nullptr;
    decltype(&pw_stream_disconnect) streamDisconnect = nullptr;
    decltype(&pw_stream_destroy) streamDestroy = nullptr;
};

std::mutex g_apiMutex;
Api g_api;
bool g_apiTried = false;
std::string g_apiReason;

template <typename Fn> bool load(void *handle, Fn &fn, const char *name, std::string &reason)
{
    void *symbol = dlsym(handle, name);
    if (symbol == nullptr)
    {
        reason = std::string("libpipewire-0.3.so.0 has no ") + name;
        return false;
    }
    // A function pointer from dlsym's object pointer, as POSIX means it.
    fn = reinterpret_cast<Fn>(symbol);
    return true;
}

/// The table, loaded on first use; nullptr with the reason when it cannot be.
const Api *api(std::string &reason)
{
    std::lock_guard lock(g_apiMutex);
    if (!g_apiTried)
    {
        g_apiTried = true;
        Api loaded;
        loaded.handle = dlopen("libpipewire-0.3.so.0", RTLD_NOW | RTLD_LOCAL);
        if (loaded.handle == nullptr)
        {
            // Under g_apiMutex, and dlopen is called nowhere else here: the
            // one caller of dlerror reads its own failure.
            const char *why = dlerror(); // NOLINT(concurrency-mt-unsafe)
            g_apiReason = why != nullptr ? why : "libpipewire-0.3.so.0 cannot be loaded";
        }
        else
        {
            const bool ok = load(loaded.handle, loaded.init, "pw_init", g_apiReason) &&
                            load(loaded.handle, loaded.threadLoopNew, "pw_thread_loop_new", g_apiReason) &&
                            load(loaded.handle, loaded.threadLoopGetLoop, "pw_thread_loop_get_loop", g_apiReason) &&
                            load(loaded.handle, loaded.threadLoopStart, "pw_thread_loop_start", g_apiReason) &&
                            load(loaded.handle, loaded.threadLoopStop, "pw_thread_loop_stop", g_apiReason) &&
                            load(loaded.handle, loaded.threadLoopLock, "pw_thread_loop_lock", g_apiReason) &&
                            load(loaded.handle, loaded.threadLoopUnlock, "pw_thread_loop_unlock", g_apiReason) &&
                            load(loaded.handle, loaded.threadLoopDestroy, "pw_thread_loop_destroy", g_apiReason) &&
                            load(loaded.handle, loaded.contextNew, "pw_context_new", g_apiReason) &&
                            load(loaded.handle, loaded.contextConnectFd, "pw_context_connect_fd", g_apiReason) &&
                            load(loaded.handle, loaded.contextDestroy, "pw_context_destroy", g_apiReason) &&
                            load(loaded.handle, loaded.coreDisconnect, "pw_core_disconnect", g_apiReason) &&
                            load(loaded.handle, loaded.propertiesNew, "pw_properties_new", g_apiReason) &&
                            load(loaded.handle, loaded.streamNew, "pw_stream_new", g_apiReason) &&
                            load(loaded.handle, loaded.streamAddListener, "pw_stream_add_listener", g_apiReason) &&
                            load(loaded.handle, loaded.streamConnect, "pw_stream_connect", g_apiReason) &&
                            load(loaded.handle, loaded.streamUpdateParams, "pw_stream_update_params", g_apiReason) &&
                            load(loaded.handle, loaded.streamDequeueBuffer, "pw_stream_dequeue_buffer", g_apiReason) &&
                            load(loaded.handle, loaded.streamQueueBuffer, "pw_stream_queue_buffer", g_apiReason) &&
                            load(loaded.handle, loaded.streamDisconnect, "pw_stream_disconnect", g_apiReason) &&
                            load(loaded.handle, loaded.streamDestroy, "pw_stream_destroy", g_apiReason);
            if (ok)
            {
                loaded.init(nullptr, nullptr);
                g_api = loaded;
                g_apiReason.clear();
            }
            else
            {
                dlclose(loaded.handle);
            }
        }
    }
    if (g_api.handle == nullptr)
    {
        reason = g_apiReason;
        return nullptr;
    }
    return &g_api;
}
} // namespace

bool available(std::string &reason)
{
    return api(reason) != nullptr;
}

namespace
{
/// One stream and its latest frame. The PipeWire callbacks run on the
/// thread loop; latestFrame() reads under the owner's mutex.
struct StreamState
{
    Streams::Impl *owner = nullptr;
    std::uint32_t node = 0;
    pw_stream *stream = nullptr;
    spa_hook listener{};
    spa_video_info_raw format{};
    bool haveFormat = false;
    Image latest;
    bool haveFrame = false;
    std::string error;
    // Spec 067: what the compositor said about the frames since the last
    // nextFrame(). Starts as "everything changed".
    std::uint64_t sequence = 0;
    bool wholeDamage = true;
    std::vector<Rect> damage;
    bool cursorKnown = false;
    int32_t cursorX = 0;
    int32_t cursorY = 0;
};
} // namespace

class Streams::Impl
{
  public:
    ~Impl()
    {
        close();
    }

    bool open(int32_t fd, const std::vector<std::uint32_t> &nodes, std::string &error);
    bool latestFrame(std::uint32_t node, Image &out, int32_t waitMs, std::string &error);
    bool nextFrame(std::uint32_t node, std::uint64_t after, int32_t waitMs, StreamFrame &out, std::string &error);
    void close();
    bool isOpen() const
    {
        return core_ != nullptr;
    }

    std::mutex mutex;
    std::condition_variable frames;
    const Api *api = nullptr;

  private:
    static void onParamChanged(void *data, std::uint32_t id, const spa_pod *param);
    static void onProcess(void *data);
    static void onStateChanged(void *data, pw_stream_state old, pw_stream_state state, const char *error);
    static void copyFrame(StreamState &state, const spa_buffer *buffer);

    pw_thread_loop *loop_ = nullptr;
    pw_context *context_ = nullptr;
    pw_core *core_ = nullptr;
    std::vector<std::unique_ptr<StreamState>> streams_;
    static const pw_stream_events kEvents;
};

const pw_stream_events Streams::Impl::kEvents = []
{
    pw_stream_events events{};
    events.version = PW_VERSION_STREAM_EVENTS;
    events.param_changed = &Streams::Impl::onParamChanged;
    events.process = &Streams::Impl::onProcess;
    events.state_changed = &Streams::Impl::onStateChanged;
    return events;
}();

void Streams::Impl::onStateChanged(void *data, pw_stream_state, pw_stream_state state, const char *error)
{
    auto *self = static_cast<StreamState *>(data);
    if (state == PW_STREAM_STATE_ERROR)
    {
        std::lock_guard lock(self->owner->mutex);
        self->error = error != nullptr ? error : "the stream failed";
        LOG_ERROR("PipeWire: node {}: {}\n", self->node, self->error);
        self->owner->frames.notify_all();
        return;
    }
    // Said at info: a stream that stops at "paused" is the one fact a field
    // log needs to tell a link that never formed from a format never agreed.
    static constexpr const char *kNames[] = {"unconnected", "connecting", "paused", "streaming"};
    const int32_t index = static_cast<int32_t>(state);
    LOG_INFO("PipeWire: node {} {}\n", self->node, index >= 0 && index < 4 ? kNames[index] : "in an unknown state");
}

void Streams::Impl::onParamChanged(void *data, std::uint32_t id, const spa_pod *param)
{
    auto *self = static_cast<StreamState *>(data);
    if (param == nullptr || id != SPA_PARAM_Format)
    {
        return;
    }
    std::uint32_t mediaType = 0;
    std::uint32_t mediaSubtype = 0;
    if (spa_format_parse(param, &mediaType, &mediaSubtype) < 0 || mediaType != SPA_MEDIA_TYPE_video ||
        mediaSubtype != SPA_MEDIA_SUBTYPE_raw)
    {
        LOG_ERROR("PipeWire: node {} offers a format that is not raw video ({}/{})\n", self->node, mediaType,
                  mediaSubtype);
        return;
    }
    spa_video_info_raw format{};
    if (spa_format_video_raw_parse(param, &format) < 0)
    {
        LOG_ERROR("PipeWire: node {}: its raw video format could not be read\n", self->node);
        return;
    }
    {
        std::lock_guard lock(self->owner->mutex);
        self->format = format;
        self->haveFormat = true;
    }
    LOG_INFO("PipeWire: node {} gives {}x{} format {}\n", self->node, format.size.width, format.size.height,
             static_cast<int32_t>(format.format));

    // Buffers in memory the process can read (no DMA-BUF): the stream maps
    // them (PW_STREAM_FLAG_MAP_BUFFERS).
    std::uint8_t storage[1024];
    spa_pod_builder builder{};
    spa_pod_builder_init(&builder, storage, sizeof(storage));
    spa_pod_frame frame{};
    spa_pod_builder_push_object(&builder, &frame, SPA_TYPE_OBJECT_ParamBuffers, SPA_PARAM_Buffers);
    spa_pod_builder_add(&builder, SPA_PARAM_BUFFERS_buffers, SPA_POD_CHOICE_RANGE_Int(4, 2, 8),
                        SPA_PARAM_BUFFERS_blocks, SPA_POD_Int(1), SPA_PARAM_BUFFERS_dataType,
                        SPA_POD_CHOICE_FLAGS_Int((1 << SPA_DATA_MemPtr) | (1 << SPA_DATA_MemFd)), 0);
    const spa_pod *buffers = static_cast<const spa_pod *>(spa_pod_builder_pop(&builder, &frame));

    // What changed and where the pointer is (spec 067): asked for beside the
    // buffers; a compositor that has neither simply sends none.
    std::uint8_t metaStorage[512];
    spa_pod_builder metaBuilder{};
    spa_pod_builder_init(&metaBuilder, metaStorage, sizeof(metaStorage));
    spa_pod_frame metaFrame{};
    spa_pod_builder_push_object(&metaBuilder, &metaFrame, SPA_TYPE_OBJECT_ParamMeta, SPA_PARAM_Meta);
    spa_pod_builder_add(&metaBuilder, SPA_PARAM_META_type, SPA_POD_Id(SPA_META_VideoDamage), SPA_PARAM_META_size,
                        SPA_POD_CHOICE_RANGE_Int(static_cast<int32_t>(sizeof(spa_meta_region)) * 16,
                                                 static_cast<int32_t>(sizeof(spa_meta_region)),
                                                 static_cast<int32_t>(sizeof(spa_meta_region)) * 16),
                        0);
    const spa_pod *damageMeta = static_cast<const spa_pod *>(spa_pod_builder_pop(&metaBuilder, &metaFrame));
    std::uint8_t cursorStorage[512];
    spa_pod_builder cursorBuilder{};
    spa_pod_builder_init(&cursorBuilder, cursorStorage, sizeof(cursorStorage));
    spa_pod_frame cursorFrame{};
    const auto cursorSize = [](int32_t side)
    { return static_cast<int32_t>(sizeof(spa_meta_cursor) + sizeof(spa_meta_bitmap)) + side * side * 4; };
    spa_pod_builder_push_object(&cursorBuilder, &cursorFrame, SPA_TYPE_OBJECT_ParamMeta, SPA_PARAM_Meta);
    spa_pod_builder_add(&cursorBuilder, SPA_PARAM_META_type, SPA_POD_Id(SPA_META_Cursor), SPA_PARAM_META_size,
                        SPA_POD_CHOICE_RANGE_Int(cursorSize(64), cursorSize(1), cursorSize(256)), 0);
    const spa_pod *cursorMeta = static_cast<const spa_pod *>(spa_pod_builder_pop(&cursorBuilder, &cursorFrame));

    const spa_pod *params[3] = {buffers, damageMeta, cursorMeta};
    self->owner->api->streamUpdateParams(self->stream, params, 3);
}

void Streams::Impl::copyFrame(StreamState &state, const spa_buffer *buffer)
{
    // What the compositor said (spec 067): the changed regions, in the
    // buffer's pixels, and where the pointer is. A damage list with no
    // valid region says nothing, which is read as "all of it".
    std::vector<Rect> damage;
    if (const spa_meta *meta = spa_buffer_find_meta(buffer, SPA_META_VideoDamage); meta != nullptr)
    {
        const auto *region = static_cast<const spa_meta_region *>(meta->data);
        for (; spa_meta_check(region, meta) && spa_meta_region_is_valid(region); ++region)
        {
            damage.push_back(Rect{region->region.position.x, region->region.position.y,
                                  static_cast<int32_t>(region->region.size.width),
                                  static_cast<int32_t>(region->region.size.height)});
        }
    }
    bool cursorSeen = false;
    bool cursorOn = false;
    int32_t cursorX = 0;
    int32_t cursorY = 0;
    if (const spa_meta *meta = spa_buffer_find_meta(buffer, SPA_META_Cursor); meta != nullptr)
    {
        const auto *cursor = static_cast<const spa_meta_cursor *>(meta->data);
        if (spa_meta_check(cursor, meta))
        {
            cursorSeen = true;
            cursorOn = spa_meta_cursor_is_valid(cursor);
            cursorX = cursor->position.x;
            cursorY = cursor->position.y;
        }
    }

    // Said for the first few frames: which metadata the compositor put in the
    // buffer (what the pointer and the damage depend on).
    static int32_t said = 0;
    if (said < 4)
    {
        ++said;
        std::string metas;
        for (std::uint32_t i = 0; i < buffer->n_metas; ++i)
        {
            metas += " " + std::to_string(buffer->metas[i].type) + "(" + std::to_string(buffer->metas[i].size) + ")";
        }
        LOG_INFO("PipeWire: node {} buffer metadata (type(size)):{} -- video damage {}, cursor {}\n", state.node,
                 metas.empty() ? " none" : metas, static_cast<std::uint32_t>(SPA_META_VideoDamage),
                 static_cast<std::uint32_t>(SPA_META_Cursor));
    }

    const spa_data &data = buffer->datas[0];
    int32_t width = static_cast<int32_t>(state.format.size.width);
    int32_t height = static_cast<int32_t>(state.format.size.height);
    int32_t cropX = 0;
    int32_t cropY = 0;
    Image image;
    bool havePixels = false;
    if (data.data != nullptr && data.chunk != nullptr && data.chunk->size != 0 && state.haveFormat && width > 0 &&
        height > 0)
    {
        const int32_t sourceStride =
            data.chunk->stride > 0 ? data.chunk->stride : static_cast<int32_t>(data.chunk->size) / height;
        // The compositor may share a larger buffer and say which part is the
        // screen.
        if (const auto *crop = static_cast<const spa_meta_region *>(
                spa_buffer_find_meta_data(buffer, SPA_META_VideoCrop, sizeof(spa_meta_region)));
            crop != nullptr && crop->region.size.width > 0 && crop->region.size.height > 0 &&
            static_cast<int32_t>(crop->region.size.width) <= width &&
            static_cast<int32_t>(crop->region.size.height) <= height)
        {
            cropX = crop->region.position.x;
            cropY = crop->region.position.y;
            width = static_cast<int32_t>(crop->region.size.width);
            height = static_cast<int32_t>(crop->region.size.height);
        }
        const auto *source = static_cast<const std::uint8_t *>(data.data);
        const std::size_t available = static_cast<std::size_t>(data.chunk->offset) + data.chunk->size;
        if (static_cast<std::size_t>(cropY + height) * static_cast<std::size_t>(sourceStride) <= available)
        {
            source += data.chunk->offset;
            image.width = width;
            image.height = height;
            image.stride = width * 4;
            image.pixels.resize(static_cast<std::size_t>(image.stride) * static_cast<std::size_t>(height));
            const bool swapRedBlue =
                state.format.format == SPA_VIDEO_FORMAT_RGBx || state.format.format == SPA_VIDEO_FORMAT_RGBA;
            for (int32_t y = 0; y < height; ++y)
            {
                const std::uint8_t *in = source +
                                         static_cast<std::size_t>(cropY + y) * static_cast<std::size_t>(sourceStride) +
                                         static_cast<std::size_t>(cropX) * 4;
                std::uint8_t *out =
                    image.pixels.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(image.stride);
                if (swapRedBlue)
                {
                    for (int32_t x = 0; x < width; ++x)
                    {
                        out[x * 4 + 0] = in[x * 4 + 2];
                        out[x * 4 + 1] = in[x * 4 + 1];
                        out[x * 4 + 2] = in[x * 4 + 0];
                        out[x * 4 + 3] = 255;
                    }
                }
                else
                {
                    std::memcpy(out, in, static_cast<std::size_t>(image.stride));
                    for (int32_t x = 0; x < width; ++x)
                    {
                        out[x * 4 + 3] = 255;
                    }
                }
            }
            havePixels = true;
        }
    }
    if (!havePixels && !cursorSeen)
    {
        return;
    }
    std::lock_guard lock(state.owner->mutex);
    if (havePixels)
    {
        state.latest = std::move(image);
        state.haveFrame = true;
        if (damage.empty())
        {
            state.wholeDamage = true;
        }
        else if (!state.wholeDamage)
        {
            for (Rect r : damage)
            {
                r.x -= cropX;
                r.y -= cropY;
                state.damage.push_back(r);
            }
            if (state.damage.size() > 64)
            {
                state.wholeDamage = true; // too many to keep apart
                state.damage.clear();
            }
        }
    }
    if (cursorSeen)
    {
        state.cursorKnown = cursorOn;
        state.cursorX = cursorX - cropX;
        state.cursorY = cursorY - cropY;
    }
    ++state.sequence;
    state.owner->frames.notify_all();
}

void Streams::Impl::onProcess(void *data)
{
    auto *self = static_cast<StreamState *>(data);
    const Api *pw = self->owner->api;
    // The newest buffer is the frame; the ones behind it go straight back.
    pw_buffer *newest = nullptr;
    while (pw_buffer *buffer = pw->streamDequeueBuffer(self->stream))
    {
        if (newest != nullptr)
        {
            pw->streamQueueBuffer(self->stream, newest);
        }
        newest = buffer;
    }
    if (newest == nullptr)
    {
        return;
    }
    copyFrame(*self, newest->buffer);
    pw->streamQueueBuffer(self->stream, newest);
}

bool Streams::Impl::open(int32_t fd, const std::vector<std::uint32_t> &nodes, std::string &error)
{
    api = PipeWire::api(error);
    if (api == nullptr)
    {
        ::close(fd);
        return false;
    }
    loop_ = api->threadLoopNew("kaiwa-screencast", nullptr);
    context_ = loop_ != nullptr ? api->contextNew(api->threadLoopGetLoop(loop_), nullptr, 0) : nullptr;
    if (context_ == nullptr || api->threadLoopStart(loop_) < 0)
    {
        error = "PipeWire's loop could not be started";
        ::close(fd);
        close();
        return false;
    }
    api->threadLoopLock(loop_);
    // The descriptor is the connection's from here, closed with it.
    core_ = api->contextConnectFd(context_, fd, nullptr, 0);
    if (core_ == nullptr)
    {
        api->threadLoopUnlock(loop_);
        error = "cannot connect to PipeWire on the portal's descriptor";
        close();
        return false;
    }
    for (const std::uint32_t node : nodes)
    {
        auto state = std::make_unique<StreamState>();
        state->owner = this;
        state->node = node;
        // The node is named by the connect call's target id, as the portal
        // gives it. Not by target.object: the session manager reads that as
        // an object serial or a node name, and the portal's number is
        // neither, so the stream was never linked - it sat in PAUSED and no
        // frame came (Ubuntu 26.04, GNOME 50, 2026-09-29).
        pw_properties *properties = api->propertiesNew(PW_KEY_MEDIA_TYPE, "Video", PW_KEY_MEDIA_CATEGORY, "Capture",
                                                       PW_KEY_MEDIA_ROLE, "Screen", nullptr);
        state->stream = api->streamNew(core_, "KaiwaLens", properties);
        if (state->stream == nullptr)
        {
            continue;
        }
        api->streamAddListener(state->stream, &state->listener, &kEvents, state.get());

        // Any size, any rate, one of the four byte orders copyFrame reads.
        std::uint8_t storage[1024];
        spa_pod_builder builder{};
        spa_pod_builder_init(&builder, storage, sizeof(storage));
        spa_pod_frame frame{};
        spa_rectangle sizeDefault{1920, 1080};
        spa_rectangle sizeMin{1, 1};
        spa_rectangle sizeMax{16384, 16384};
        spa_fraction rateDefault{30, 1};
        spa_fraction rateMin{0, 1};
        spa_fraction rateMax{1000, 1};
        spa_pod_builder_push_object(&builder, &frame, SPA_TYPE_OBJECT_Format, SPA_PARAM_EnumFormat);
        spa_pod_builder_add(&builder, SPA_FORMAT_mediaType, SPA_POD_Id(SPA_MEDIA_TYPE_video), SPA_FORMAT_mediaSubtype,
                            SPA_POD_Id(SPA_MEDIA_SUBTYPE_raw), SPA_FORMAT_VIDEO_format,
                            SPA_POD_CHOICE_ENUM_Id(5, SPA_VIDEO_FORMAT_BGRx, SPA_VIDEO_FORMAT_BGRx,
                                                   SPA_VIDEO_FORMAT_BGRA, SPA_VIDEO_FORMAT_RGBx, SPA_VIDEO_FORMAT_RGBA),
                            SPA_FORMAT_VIDEO_size, SPA_POD_CHOICE_RANGE_Rectangle(&sizeDefault, &sizeMin, &sizeMax),
                            SPA_FORMAT_VIDEO_framerate, SPA_POD_CHOICE_RANGE_Fraction(&rateDefault, &rateMin, &rateMax),
                            0);
        const spa_pod *params[1] = {static_cast<const spa_pod *>(spa_pod_builder_pop(&builder, &frame))};
        // pw_stream_flags is a flag set the C API combines with |; C++ needs
        // the cast, and the combined value is one the library expects.
        // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
        const auto flags = static_cast<pw_stream_flags>(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS);
        const int32_t connected = api->streamConnect(state->stream, PW_DIRECTION_INPUT, node, flags, params, 1);
        if (connected < 0)
        {
            LOG_ERROR("PipeWire: node {} refused the connection ({})\n", node, connected);
            api->streamDestroy(state->stream);
            continue;
        }
        streams_.push_back(std::move(state));
    }
    api->threadLoopUnlock(loop_);
    if (streams_.empty())
    {
        error = "no PipeWire stream could be opened";
        close();
        return false;
    }
    return true;
}

bool Streams::Impl::latestFrame(std::uint32_t node, Image &out, int32_t waitMs, std::string &error)
{
    StreamState *found = nullptr;
    for (const auto &state : streams_)
    {
        if (state->node == node)
        {
            found = state.get();
        }
    }
    if (found == nullptr)
    {
        error = "no stream for PipeWire node " + std::to_string(node);
        return false;
    }
    std::unique_lock lock(mutex);
    frames.wait_for(lock, std::chrono::milliseconds(waitMs),
                    [found] { return found->haveFrame || !found->error.empty(); });
    if (!found->error.empty())
    {
        error = found->error;
        return false;
    }
    if (!found->haveFrame)
    {
        error = "no frame from PipeWire node " + std::to_string(node) + " within " + std::to_string(waitMs) + " ms";
        return false;
    }
    out = found->latest;
    return true;
}

bool Streams::Impl::nextFrame(std::uint32_t node, std::uint64_t after, int32_t waitMs, StreamFrame &out,
                              std::string &error)
{
    error.clear();
    StreamState *found = nullptr;
    for (const auto &state : streams_)
    {
        if (state->node == node)
        {
            found = state.get();
        }
    }
    if (found == nullptr)
    {
        error = "no stream for PipeWire node " + std::to_string(node);
        return false;
    }
    std::unique_lock lock(mutex);
    frames.wait_for(lock, std::chrono::milliseconds(waitMs),
                    [found, after] { return (found->haveFrame && found->sequence > after) || !found->error.empty(); });
    if (!found->error.empty())
    {
        error = found->error;
        return false;
    }
    if (!found->haveFrame || found->sequence <= after)
    {
        return false; // nothing changed: the screen is still
    }
    out.image = found->latest;
    out.sequence = found->sequence;
    out.damageKnown = !found->wholeDamage;
    out.damage = std::move(found->damage);
    out.cursorKnown = found->cursorKnown;
    out.cursorX = found->cursorX;
    out.cursorY = found->cursorY;
    found->damage.clear();
    found->wholeDamage = false;
    return true;
}

void Streams::Impl::close()
{
    if (api == nullptr)
    {
        return;
    }
    if (loop_ != nullptr)
    {
        api->threadLoopStop(loop_);
    }
    for (const auto &state : streams_)
    {
        api->streamDisconnect(state->stream);
        api->streamDestroy(state->stream);
    }
    streams_.clear();
    if (core_ != nullptr)
    {
        api->coreDisconnect(core_);
        core_ = nullptr;
    }
    if (context_ != nullptr)
    {
        api->contextDestroy(context_);
        context_ = nullptr;
    }
    if (loop_ != nullptr)
    {
        api->threadLoopDestroy(loop_);
        loop_ = nullptr;
    }
}

Streams::Streams() : impl_(std::make_unique<Impl>())
{
}

Streams::~Streams() = default;

bool Streams::open(int32_t fd, const std::vector<std::uint32_t> &nodes, std::string &error)
{
    close();
    return impl_->open(fd, nodes, error);
}

bool Streams::latestFrame(std::uint32_t node, Image &out, int32_t waitMs, std::string &error)
{
    return impl_->latestFrame(node, out, waitMs, error);
}

bool Streams::nextFrame(std::uint32_t node, std::uint64_t after, int32_t waitMs, StreamFrame &out, std::string &error)
{
    return impl_->nextFrame(node, after, waitMs, out, error);
}

bool Streams::isOpen() const
{
    return impl_->isOpen();
}

void Streams::close()
{
    impl_->close();
}

} // namespace Kaiwa::Platform::PipeWire
