#include "decode.h"

#include <ctrack.hpp>

#include <GLES2/gl2ext.h>

#include "videoframeitem.h"

#include "../net/telemetry.h"
#include "../settings.h"

namespace Platform {

namespace {
/// Finds the next Annex-B NAL unit in the byte stream.
bool nextAnnexBNal(const uint8_t *data, const size_t size, size_t &cursor, size_t &nalStart, size_t &nalSize)
{
    CTRACK;

    while (cursor + 3 < size) {
        if (data[cursor] == 0x00 && data[cursor + 1] == 0x00) {
            const size_t startCodeSize = data[cursor + 2] == 0x01
                ? 3
                : (cursor + 3 < size && data[cursor + 2] == 0x00 && data[cursor + 3] == 0x01 ? 4 : 0);
            if (startCodeSize != 0) {
                nalStart = cursor + startCodeSize;
                if (nalStart >= size) {
                    return false;
                }

                size_t next = nalStart;
                bool foundNext = false;
                while (next + 3 < size) {
                    if (data[next] == 0x00 && data[next + 1] == 0x00
                        && (data[next + 2] == 0x01
                            || (next + 3 < size && data[next + 2] == 0x00 && data[next + 3] == 0x01))) {
                        foundNext = true;
                        break;
                    }
                    ++next;
                }

                if (!foundNext) {
                    next = size;
                }

                nalSize = next - nalStart;
                cursor = next;
                return true;
            }
        }

        ++cursor;
    }

    return false;
}

/// Checks whether an H.265 NAL unit is a key frame.
bool isKeyFrameH265(const uint8_t *data, const size_t size)
{
    CTRACK;

    size_t cursor = 0;
    size_t nalStart = 0;
    size_t nalSize = 0;

    while (nextAnnexBNal(data, size, cursor, nalStart, nalSize)) {
        const uint8_t nalType = (data[nalStart] >> 1) & 0x3F;
        if (nalType == 19 || nalType == 20 || nalType == 21) {
            return true;
        }
    }

    return false;
}

/// Extracts codec configuration data from H.265 headers.
void extractCSDH265(
    const uint8_t *data,
    const size_t size,
    std::vector<uint8_t> &vps,
    std::vector<uint8_t> &sps,
    std::vector<uint8_t> &pps
)
{
    CTRACK;

    size_t cursor = 0;
    size_t nalStart = 0;
    size_t nalSize = 0;

    while (nextAnnexBNal(data, size, cursor, nalStart, nalSize)) {
        const uint8_t nalType = (data[nalStart] >> 1) & 0x3F;

        if (nalType == 32) {
            vps.assign(data + nalStart, data + nalStart + nalSize);
        } else if (nalType == 33) {
            sps.assign(data + nalStart, data + nalStart + nalSize);
        } else if (nalType == 34) {
            pps.assign(data + nalStart, data + nalStart + nalSize);
        }
    }
}
} // namespace

VideoDecoder::VideoDecoder(QObject *parent)
    : QObject(parent)
{}

VideoDecoder::~VideoDecoder()
{
    release();
}

bool VideoDecoder::init(const int width, const int height)
{
    const auto ret = init_core(width, height);
    if (!ret) {
        release();
    }

    return ret;
}

bool VideoDecoder::init_core(const int width, const int height)
{
    std::lock_guard lock(m_codecMutex);

    if (m_initialized) {
        qDebug() << "Tried to re-init VideoDecoder while alreay init'd.";
        return true;
    }

    m_width = width;
    m_height = height;
    m_resolutionDetected = width > 0 && height > 0;
    m_consecutiveTALs = 0;

    media_status_t status = AImageReader_new(
        width,
        height,
        AIMAGE_FORMAT_PRIVATE, // most common
        kImageReaderMaxImages,
        &m_imageReader
    );
    switch (status) {
    case AMEDIA_OK: {
        // Most likely case. We can continue normally.
        break;
    }
    case AMEDIA_ERROR_INVALID_PARAMETER: {
        qWarning() << "AImageReader_new failed:" << status;
        return false;
    }
    case AMEDIA_ERROR_UNKNOWN: {
        qWarning() << "AImageReader_new failed with unknown error.";
        return false;
    }
    default: {
        qWarning() << "AImageReader_new failed with unexpected error code:" << status;
        return false;
    }
    }

    // Get ANativeWindow from the reader
    status = AImageReader_getWindow(m_imageReader, &m_window);
    if (status != AMEDIA_OK) {
        qWarning() << "AImageReader_getWindow failed:" << status;
        AImageReader_delete(m_imageReader);
        m_imageReader = nullptr;
        return false;
    }

    // Set up the image listener (callback from decoder thread)
    AImageReader_ImageListener listener;
    listener.context = this;
    listener.onImageAvailable = &onImageAvailable;
    AImageReader_setImageListener(m_imageReader, &listener);

    // Create MediaCodec decoder
    m_codec = AMediaCodec_createDecoderByType("video/hevc");
    if (!m_codec) {
        qCritical() << "Failed to create MediaCodec decoder";
        return false;
    }

    m_format = AMediaFormat_new();
    AMediaFormat_setString(m_format, AMEDIAFORMAT_KEY_MIME, "video/hevc");
    AMediaFormat_setInt32(m_format, AMEDIAFORMAT_KEY_WIDTH, width);
    AMediaFormat_setInt32(m_format, AMEDIAFORMAT_KEY_HEIGHT, height);
    AMediaFormat_setInt32(m_format, AMEDIAFORMAT_KEY_PRIORITY, 0);

    // Set CSD if available: HEVC expects VPS + SPS + PPS concatenated into "csd-0",
    // each prefixed with a 4-byte Annex-B start code.
    if (m_csdReady && !m_vps.empty() && !m_sps.empty() && !m_pps.empty()) {
        std::vector<uint8_t> csd0;
        csd0.reserve(12 + m_vps.size() + m_sps.size() + m_pps.size());

        const auto appendNal = [&csd0](const std::vector<uint8_t> &nal) {
            constexpr std::array<uint8_t, 4> startCode{ 0x00, 0x00, 0x00, 0x01 };
            csd0.insert(csd0.end(), startCode.begin(), startCode.end());
            csd0.insert(csd0.end(), nal.begin(), nal.end());
        };

        appendNal(m_vps);
        appendNal(m_sps);
        appendNal(m_pps);

        AMediaFormat_setBuffer(m_format, "csd-0", csd0.data(), csd0.size());
    }

    // Configure MediaCodec with the ANativeWindow (surface)
    status = AMediaCodec_configure(m_codec, m_format, m_window, nullptr, 0);
    if (status != AMEDIA_OK) {
        qCritical() << "AMediaCodec_configure with surface failed:" << status;
        return false;
    }

    qDebug() << "init() about to AMediaCodec_start";

    status = AMediaCodec_start(m_codec);
    if (status != AMEDIA_OK) {
        qCritical() << "AMediaCodec_start failed:" << status;
        return false;
    }

    m_initialized = true;
    qDebug() << "MediaCodec decoder initialized with AImageReader (zero-copy)";
    return true;
}

void VideoDecoder::release()
{
    std::lock_guard lock(m_codecMutex);

    qDebug() << "release() called on" << this << "m_codec=" << (m_codec ? "non-null" : "null")
             << "m_initialized=" << m_initialized;

    /*
     * Drop the retained image BEFORE deleting the reader, so the reader's
     * internal accounting stays consistent during teardown.
     */
    // Drop both slots before tearing down the reader.
    if (m_previousImage) {
        AImage_delete(m_previousImage);
        m_previousImage = nullptr;
    }
    if (m_pendingImage) {
        AImage_delete(m_pendingImage);
        m_pendingImage = nullptr;
    }

    if (m_codec) {
        AMediaCodec_stop(m_codec);
        AMediaCodec_delete(m_codec);
        m_codec = nullptr;
    }
    if (m_format) {
        AMediaFormat_delete(m_format);
        m_format = nullptr;
    }

    if (m_imageReader) {
        AImageReader_delete(m_imageReader);
        m_imageReader = nullptr;
    }
    if (m_window) {
        ANativeWindow_release(m_window);
        m_window = nullptr;
    }

    // Destroy all cached EGL images and release our buffer references
    destroyEglImageCache();

    if (m_oesTextureIds.has_value()) {
        for (auto &tex : m_oesTextureIds.value()) {
            glDeleteTextures(1, &tex);
        }

        m_oesTextureIds = {};
    }

    m_initialized = false;
    m_width = m_height = 0;
    m_resolutionDetected = false;
    m_width = 0;
    m_height = 0;
}

void VideoDecoder::destroyEglImageCache()
{
    std::lock_guard lock(m_codecMutex);

    if (m_eglImageCache.empty()) {
        return;
    }

    const auto display = eglGetCurrentDisplay();
    for (auto& [image, bufferRef] : m_eglImageCache | std::views::values) {
        if (display != EGL_NO_DISPLAY && image != EGL_NO_IMAGE_KHR) {
            eglDestroyImageKHR(display, image);
        }
        if (bufferRef) {
            AHardwareBuffer_release(bufferRef);
        }
    }
    m_eglImageCache.clear();
}

bool VideoDecoder::flush()
{
    std::lock_guard lock(m_codecMutex);

    if (m_codec) {
        AMediaCodec_flush(m_codec);
        return true;
    }

    return false;
}

bool VideoDecoder::decode(const uint8_t *data, const size_t size)
{
    const auto [status, needsIdr] = decode_locked(data, size);

    if (needsIdr) {
        Q_EMIT needsKeyframe();
    }

    return status;
}

VideoDecoder::RetWithIdr VideoDecoder::decode_locked(const uint8_t *data, const size_t size)
{
    CTRACK;
    std::lock_guard lock(m_codecMutex);

    bool needsIdr = false;

    const bool needNalScan = m_needResync || !m_csdReady;
    const bool isKeyFrame = needNalScan ? isKeyFrameH265(data, size) : false;

    // Extract CSD from the first keyframe (or after a resync).
    if (isKeyFrame && !m_csdReady) {
        extractCSDH265(data, size, m_vps, m_sps, m_pps);
        if (!m_vps.empty() && !m_sps.empty() && !m_pps.empty()) {
            m_csdReady = true;
            qDebug() << "CSD extracted: VPS=" << m_vps.size() << "SPS=" << m_sps.size() << "PPS=" << m_pps.size();
        }
    }

    /*
     * If we're stuck waiting for CSD, ask the server for a keyframe.
     *
     * The server emits IDRs every gop_size input frames. On this codec
     * gop_size = m_fps * 2 = 130, but the source only produces ~11.8 fps,
     * so wall-clock IDR interval is ~11 seconds. A client that joins the
     * multicast group AFTER the last IDR has to wait up to 11 s before it
     * can even initialize the codec — during which it's dropping every
     * P-frame and showing nothing.
     *
     * Emit needsKeyframe() once per second while waiting. The server's
     * RequestKeyframe handler forces the next encoded frame to be an IDR,
     * which resets the clock.
     */
    if (!m_csdReady || m_needResync) {
        const auto nowNs = steadyNowNs();
        if (m_lastKeyframeRequestNs == 0 || nowNs - m_lastKeyframeRequestNs > 250'000'000LL) {
            qDebug() << "No keyframe yet — requesting IDR";
            m_lastKeyframeRequestNs = nowNs;
            needsIdr = true;
        }
    }

    // Default resolution placeholder.
    if (!m_resolutionDetected) [[unlikely]] {
        qDebug() << "Using default resolution 1920x1080 until SPS is parsed";
        m_width = 1920;
        m_height = 1080;
        m_resolutionDetected = true;
    }

    if (!m_initialized) [[unlikely]] {
        if (!m_csdReady) {
            qDebug() << "No CSD";
            return { .status = true, .needsIdr = needsIdr };
        }
        if (!init(m_width, m_height)) [[unlikely]] {
            qDebug() << "Init failure";
            return { .status = false, .needsIdr = needsIdr };
        }
    }

    if (isKeyFrame && m_needResync) {
        m_needResync = false;
    }
    if (m_needResync && !isKeyFrame) {
        qDebug() << "Resync stuff failed";
        return { .status = true, .needsIdr = needsIdr };
    }

    const auto ret = decode_frame(data, size, isKeyFrame);
    if (!ret) [[unlikely]] {
        m_needResync = true;
        qDebug() << "Resync required.";
        AMediaCodec_flush(m_codec);
        needsIdr = true;
    }

    return { .status = ret, .needsIdr = needsIdr };
}

bool VideoDecoder::decode_frame(const uint8_t *data, const size_t size, const bool isKeyFrame)
{
    const auto [status, needsIdr] = decode_frame_locked(data, size, isKeyFrame);

    if (needsIdr) {
        Q_EMIT needsKeyframe();
    }

    return status;
}

VideoDecoder::RetWithIdr
VideoDecoder::decode_frame_locked(const uint8_t *data, const size_t size, const bool isKeyFrame)
{
    CTRACK;
    std::lock_guard lock(m_codecMutex);

    bool needsIdr = false;

    // Always queue input buffer (works for both paths)
    const auto inputIndex = AMediaCodec_dequeueInputBuffer(m_codec, 0);
    if (inputIndex >= 0) [[likely]] {
        // Most likely case, we have a buffer, just continue.
    } else if (inputIndex == AMEDIACODEC_INFO_TRY_AGAIN_LATER) {
        qDebug() << "Dequeue input TAL: frame lost, requesting IDR";
        /*
         * MediaCodec's input queue was full for the whole 0 ms timeout.
         * The frame is gone; count it so the server-side policy can react.
         */
        if (++m_consecutiveTALs >= Settings::consecutiveTALLimit) {
            if (m_telemetry) {
                m_telemetry->recordDropped();
            }

            m_needResync = true;
            needsIdr = true;
        }

        return { .status = true, .needsIdr = needsIdr };
    } else {
        qWarning() << "Failed to dequeue input buffer, unexpected error occurred:" << inputIndex;
        return { .status = false, .needsIdr = needsIdr };
    }

    m_consecutiveTALs = 0;

    size_t bufferSize = 0;
    const auto inputBuffer = AMediaCodec_getInputBuffer(m_codec, to_unsigned<size_t>(inputIndex), &bufferSize);
    if (!inputBuffer) {
        qWarning() << "Failed to get input buffer: " << inputBuffer;
        return { .status = false, .needsIdr = needsIdr };
    }
    if (size > bufferSize) [[unlikely]] {
        // [TODO] handle buffer resizing.
        qWarning() << "Input data too large:" << size << ">" << bufferSize;
        return { .status = false, .needsIdr = needsIdr };
    }
    memcpy(inputBuffer, data, size);

    const uint32_t flags = isKeyFrame ? AMEDIACODEC_BUFFER_FLAG_KEY_FRAME : 0;
    const auto status = AMediaCodec_queueInputBuffer(
        m_codec,
        to_unsigned<size_t>(inputIndex),
        0,
        size,
        static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch())
                .count()
        ),
        flags
    );
    if (status != AMEDIA_OK) [[unlikely]] {
        qWarning() << "MC Failed to queue input buffer:" << status;
        return { .status = false, .needsIdr = needsIdr };
    }

    AMediaCodecBufferInfo info{};
    for (;;) {
        const auto outIdx = AMediaCodec_dequeueOutputBuffer(m_codec, &info, 0);

        if (outIdx >= 0) {
            AMediaCodec_releaseOutputBuffer(m_codec, to_unsigned<size_t>(outIdx), true);
            continue; // more than one frame may be ready
        }
        if (outIdx == AMEDIACODEC_INFO_TRY_AGAIN_LATER) {
            break;
        }
        if (outIdx == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
            qDebug() << "Format changed!";
            continue;
        }
        if (outIdx == AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED) {
            continue;
        }

        qWarning() << "Unexpected output result:" << outIdx;
        break;
    }

    return { .status = true, .needsIdr = needsIdr };
}

void VideoDecoder::onImageAvailable(void *, AImageReader *) {}

bool VideoDecoder::consumeFrame()
{
    std::lock_guard lock(m_codecMutex);

    if (!m_imageReader) {
        qDebug() << "Invalid consume.";
        return false;
    }

    CTRACK;

    /*
     * Two-frame hold:
     *
     *   frame N   -> m_pendingImage  = AImage_N  (may still be drawing)
     *   frame N+1 -> m_previousImage = AImage_N  (release next call)
     *   frame N+2 -> AImage_delete(m_previousImage = AImage_N)   safe now
     *
     * One frame is not enough: glDrawArrays queues asynchronously and the
     * GPU may still be sampling EGLImage_N when the next frame begins. If
     * we release AImage_N at that point, MediaCodec can start writing into
     * buffer N while the GPU reads it, producing exactly the "half the
     * frame is from an older image" artifact.
     */
    if (m_previousImage) {
        AImage_delete(m_previousImage);
        m_previousImage = nullptr;
    }
    m_previousImage = m_pendingImage;
    m_pendingImage = nullptr;

    AImage *image = nullptr;
    auto status = AImageReader_acquireLatestImage(m_imageReader, &image);
    if (m_telemetry) {
        m_telemetry->setDecodeQueueDepth(0);
    }

    switch (status) {
    case AMEDIA_OK:
        [[likely]]
        {
            const auto renderNs = steadyNowNs();
            const auto recvNs = m_lastInputNs.load(std::memory_order_relaxed);
            if (recvNs > 0 && m_latencyCallback) {
                m_latencyCallback(renderNs - recvNs);
            }
            break;
        }
    case AMEDIA_IMGREADER_NO_BUFFER_AVAILABLE:
        qDebug() << "No available buffers";
        return false;
    case AMEDIA_IMGREADER_MAX_IMAGES_ACQUIRED:
        qWarning() << "MC IR Too many IMG acquired.";
        return false;
    default:
        qWarning() << "AImageReader_acquireNextImage failed:" << status;
        return false;
    }

    AHardwareBuffer *hardwareBuffer = nullptr;
    status = AImage_getHardwareBuffer(image, &hardwareBuffer);
    if (status != AMEDIA_OK || !hardwareBuffer) [[unlikely]] {
        qWarning() << "Failed to get AHardwareBuffer from image";
        AImage_delete(image);
        return false;
    }

    updateTextureFromHardwareBuffer(hardwareBuffer);
    m_pendingImage = image;

    return true;
}

void VideoDecoder::updateTextureFromHardwareBuffer(AHardwareBuffer *buffer)
{
    CTRACK;
    std::lock_guard lock(m_codecMutex);

    const auto display = eglGetCurrentDisplay();
    if (display == EGL_NO_DISPLAY) [[unlikely]] {
        qWarning() << "No current EGL display";
        return;
    }

    const auto clientBuffer = eglGetNativeClientBufferANDROID(buffer);
    if (!clientBuffer) [[unlikely]] {
        qWarning() << "eglGetNativeClientBufferANDROID failed";
        return;
    }

    auto eglImage = EGL_NO_IMAGE_KHR;

    const auto it = m_eglImageCache.find(buffer);
    if (it != m_eglImageCache.end()) [[likely]] {
        eglImage = it->second.image;
    } else {
        constexpr EGLint attribs[] = { EGL_IMAGE_PRESERVED_KHR, EGL_TRUE, EGL_NONE };
        eglImage = eglCreateImageKHR(display, EGL_NO_CONTEXT, EGL_NATIVE_BUFFER_ANDROID, clientBuffer, attribs);
        if (eglImage == EGL_NO_IMAGE_KHR) [[unlikely]] {
            qWarning() << "eglCreateImageKHR failed";
            return;
        }

        if (m_eglImageCache.size() >= kMaxCachedEglImages) [[unlikely]] {
            const auto victim = m_eglImageCache.begin();
            eglDestroyImageKHR(display, victim->second.image);
            AHardwareBuffer_release(victim->second.bufferRef);
            m_eglImageCache.erase(victim);
        }

        AHardwareBuffer_acquire(buffer);
        m_eglImageCache.insert({ buffer, CachedImage{ .image = eglImage, .bufferRef = buffer } });
    }

    // Create both textures on first call, and set parameters on both.
    if (!m_oesTextureIds.has_value()) [[unlikely]] {
        m_oesTextureIds.emplace();
        auto &content = m_oesTextureIds.value();

        glGenTextures(2, content.data());

        for (const auto tex : content) {
            glBindTexture(GL_TEXTURE_EXTERNAL_OES, tex);
            glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
    }

    /*
     * Alternate to the other texture for this frame. The one we used last
     * frame is now idle (its draw completed before swapBuffers), so it is
     * safe to point it at the new EGLImage.
     */
    m_textureIndex ^= 1;

    assert(m_oesTextureIds.has_value());
    glBindTexture(GL_TEXTURE_EXTERNAL_OES, m_oesTextureIds.value()[m_textureIndex]);
    glEGLImageTargetTexture2DOES(GL_TEXTURE_EXTERNAL_OES, eglImage);
}

void VideoDecoder::invalidateGLResources()
{
    std::lock_guard lock(m_codecMutex);

    if (m_oesTextureIds.has_value()) {
        if (eglGetCurrentContext() != EGL_NO_CONTEXT) {
            glDeleteTextures(2, m_oesTextureIds->data());
        }
        m_oesTextureIds.reset();
    }

    destroyEglImageCache();
    m_textureIndex = 0;
}

} // namespace Platform
