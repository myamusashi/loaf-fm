#include "AudioMetadataReader.hpp"

#include "qfile.h"
#include "qstring.h"

extern "C" {
#include <libavformat/avformat.h>
#include <libavutil/dict.h>
#include <libavutil/log.h>
}

#include <cstdint>
#include <memory>
#include <mutex>
#include <string_view>

namespace loaf {

    namespace {

        constexpr std::int64_t kProbeSizeBytes      = 256 * 1024;
        constexpr std::int64_t kAnalyzeDurationUsec = 500000;

        struct SFormatDeleter {
            void operator()(AVFormatContext* formatContext) const noexcept {
                if (formatContext != nullptr)
                    avformat_close_input(&formatContext);
            }
        };

        using CFormatContextPtr = std::unique_ptr<AVFormatContext, SFormatDeleter>;

        std::string trimAscii(std::string_view value) {
            while (!value.empty() && static_cast<unsigned char>(value.front()) <= 0x20U)
                value.remove_prefix(1);
            while (!value.empty() && static_cast<unsigned char>(value.back()) <= 0x20U)
                value.remove_suffix(1);
            return std::string(value);
        }

        std::string readTag(const AVDictionary* dict, const char* key) {
            if (dict == nullptr)
                return {};
            const AVDictionaryEntry* entry = av_dict_get(dict, key, nullptr, 0);
            if (entry == nullptr || entry->value == nullptr)
                return {};
            return trimAscii(entry->value);
        }

        void fillFromDict(const AVDictionary* dict, SAudioMetadata& out) {
            if (dict == nullptr)
                return;
            if (out.title.empty())
                out.title = readTag(dict, "title");
            if (out.artist.empty())
                out.artist = readTag(dict, "artist");
            if (out.artist.empty())
                out.artist = readTag(dict, "album_artist");
            if (out.album.empty())
                out.album = readTag(dict, "album");
        }

    } // namespace

    SAudioMetadata CAudioMetadataReader::read(const std::filesystem::path& path) {
        static std::once_flag initOnce;
        std::call_once(initOnce, []() { av_log_set_level(AV_LOG_QUIET); });

        AVFormatContext* rawFormat = avformat_alloc_context();
        if (rawFormat == nullptr)
            return {};
        rawFormat->probesize            = kProbeSizeBytes;
        rawFormat->max_analyze_duration = kAnalyzeDurationUsec;
        rawFormat->flags |= AVFMT_FLAG_NONBLOCK;

        const QByteArray encodedPath = QFile::encodeName(QString::fromStdString(path.string()));
        if (avformat_open_input(&rawFormat, encodedPath.constData(), nullptr, nullptr) < 0)
            return {};
        CFormatContextPtr formatContext(rawFormat);

        SAudioMetadata    meta;
        fillFromDict(formatContext->metadata, meta);

        // Ogg/Opus/FLAC streams frequently place Vorbis comments on the audio stream rather than container metadata.
        if (meta.title.empty() || meta.artist.empty() || meta.album.empty()) {
            (void)avformat_find_stream_info(formatContext.get(), nullptr);
            fillFromDict(formatContext->metadata, meta);
            for (unsigned int i = 0; i < formatContext->nb_streams; ++i) {
                const AVStream* stream = formatContext->streams[i];
                if (stream != nullptr && stream->codecpar != nullptr && stream->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) {
                    fillFromDict(stream->metadata, meta);
                    break;
                }
            }
        }
        return meta;
    }

} // namespace loaf
