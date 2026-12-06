#include "metadata_extractor.hpp"

#include "../core/async_process.hpp"
#include "../core/util.hpp"
#include "../fs/file_classifier.hpp"

#include "qimagereader.h"
#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qprocess.h"

#include <fcntl.h>
#include <grp.h>
#include <pwd.h>
#include <sys/stat.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <ctime>
#include <filesystem>
#include <format>
#include <initializer_list>
#include <memory>

namespace loaf {
    namespace {

        constexpr std::array<SColumnDef, 38> kExtraColumns = {{
            {"extension", "Extension", "File System", 84, true, true, false},
            {"created", "Date Created", "File System", 145, true, false, false},
            {"accessed", "Date Accessed", "File System", 145, false, false, false},
            {"permissions", "Permissions", "File System", 96, true, true, false},
            {"owner", "Owner", "File System", 96, false, true, false},
            {"group", "Group", "File System", 96, false, true, false},
            {"symlink_target", "Link Target", "File System", 150, false, true, false},
            {"links", "Hard Links", "File System", 84, false, false, false},
            {"inode", "Inode", "File System", 100, false, true, false},
            {"mime_type", "MIME Type", "File System", 140, false, true, true},
            {"dimensions", "Dimensions", "Camera & Photo", 110, true, false, true},
            {"date_taken", "Date Taken", "Camera & Photo", 145, true, false, true},
            {"camera_make", "Camera Make", "Camera & Photo", 115, false, true, true},
            {"camera_model", "Camera Model", "Camera & Photo", 130, true, true, true},
            {"camera_id", "Camera ID", "Camera & Photo", 125, true, true, true},
            {"iso", "ISO Speed", "Camera & Photo", 84, true, true, true},
            {"aperture", "F-Stop", "Camera & Photo", 80, true, true, true},
            {"exposure_time", "Exposure Time", "Camera & Photo", 105, false, true, true},
            {"focal_length", "Focal Length", "Camera & Photo", 100, false, true, true},
            {"lens_model", "Lens Model", "Camera & Photo", 140, false, true, true},
            {"flash", "Flash Mode", "Camera & Photo", 110, false, true, true},
            {"gps", "GPS Coordinates", "Camera & Photo", 155, false, true, true},
            {"color_space", "Color Space", "Camera & Photo", 100, false, true, true},
            {"orientation", "Orientation", "Camera & Photo", 110, false, true, true},
            {"duration", "Duration", "Audio & Video", 88, true, false, true},
            {"bitrate", "Bitrate", "Audio & Video", 96, false, false, true},
            {"frame_rate", "Frame Rate", "Audio & Video", 92, false, false, true},
            {"video_codec", "Video Codec", "Audio & Video", 105, false, true, true},
            {"audio_codec", "Audio Codec", "Audio & Video", 105, false, true, true},
            {"title", "Title", "Audio & Video", 140, false, true, true},
            {"artist", "Artist", "Audio & Video", 125, true, true, true},
            {"album", "Album", "Audio & Video", 125, false, true, true},
            {"genre", "Genre", "Audio & Video", 100, false, true, true},
            {"track", "Track #", "Audio & Video", 76, false, true, true},
            {"year", "Year", "Audio & Video", 72, false, false, true},
            {"author", "Author", "Document", 125, true, true, true},
            {"pages", "Pages", "Document", 76, false, false, true},
            {"creator_tool", "Program Name", "Document", 130, false, true, true},
        }};

        std::string                          userName(std::uint32_t uid) {
            std::vector<char> buf(4096);
            struct passwd     pw{};
            struct passwd*    out = nullptr;
            if (::getpwuid_r(uid, &pw, buf.data(), buf.size(), &out) == 0 && out != nullptr && pw.pw_name != nullptr)
                return pw.pw_name;
            return std::to_string(uid);
        }

        std::string groupName(std::uint32_t gid) {
            std::vector<char> buf(4096);
            struct group      gr{};
            struct group*     out = nullptr;
            if (::getgrgid_r(gid, &gr, buf.data(), buf.size(), &out) == 0 && out != nullptr && gr.gr_name != nullptr)
                return gr.gr_name;
            return std::to_string(gid);
        }

        std::string formatTimestamp(std::int64_t secs) {
            if (secs <= 0)
                return {};
            const auto t = static_cast<std::time_t>(secs);
            std::tm    tm{};
            if (::localtime_r(&t, &tm) == nullptr)
                return {};
            return std::format("{:04d}-{:02d}-{:02d} {:02d}:{:02d}", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min);
        }

        std::string jsonFieldStr(const QJsonObject& obj, std::initializer_list<const char*> keys) {
            for (const char* k : keys) {
                const QJsonValue v = obj.value(QLatin1StringView(k));
                if (v.isString()) {
                    const QString s = v.toString().trimmed();
                    if (!s.isEmpty())
                        return s.toStdString();
                } else if (v.isDouble()) {
                    return QString::number(v.toDouble(), 'g', 15).toStdString();
                }
            }
            return {};
        }

        struct SAsyncExifState {
            QString                                                           exiftoolProgram;
            std::unordered_set<std::string>                                   want;
            std::vector<std::string>                                          regularFiles;
            std::size_t                                                       offset = 0;
            CMetadataExtractor::TMetadataBatch                                result;
            std::function<bool()>                                             cancelled;
            std::move_only_function<void(CMetadataExtractor::TMetadataBatch)> onFinished;
        };

        void runNextExifChunk(std::shared_ptr<SAsyncExifState> state) {
            constexpr std::size_t kExifChunkSize = 64;
            if (!state || (state->cancelled && state->cancelled()))
                return;
            if (state->offset >= state->regularFiles.size()) {
                if (state->onFinished)
                    state->onFinished(std::move(state->result));
                return;
            }
            const std::size_t end = std::min(state->regularFiles.size(), state->offset + kExifChunkSize);
            QStringList       qArgs{QStringLiteral("-j"), QStringLiteral("-q"), QStringLiteral("-q"), QStringLiteral("--")};
            for (std::size_t idx = state->offset; idx < end; ++idx)
                qArgs << QString::fromStdString(state->regularFiles[idx]);
            state->offset = end;

            SAsyncProcessSpec spec;
            spec.program     = state->exiftoolProgram;
            spec.args        = std::move(qArgs);
            spec.timeoutMs   = 15000;
            spec.cancelCheck = state->cancelled;

            CAsyncProcess::start(std::move(spec), [state = std::move(state)](SAsyncProcessResult res) mutable {
                if (!state || (state->cancelled && state->cancelled()) || res.cancelled)
                    return;
                if (res.ok && !res.stdoutText.empty()) {
                    const QJsonDocument doc = QJsonDocument::fromJson(QByteArray(res.stdoutText.data(), static_cast<qsizetype>(res.stdoutText.size())));
                    if (doc.isArray()) {
                        for (const QJsonValue& val : doc.array()) {
                            if (!val.isObject())
                                continue;
                            const QJsonObject obj = val.toObject();
                            const QString     src = obj.value(QStringLiteral("SourceFile")).toString();
                            if (src.isEmpty())
                                continue;
                            CMetadataExtractor::populateFromExifObject(obj, state->want, state->result[src.toStdString()]);
                        }
                    }
                }
                runNextExifChunk(std::move(state));
            });
        }

    } // namespace

    std::string CMetadataExtractor::metadataCatalogJson() {
        QJsonArray arr;
        for (const SColumnDef& col : kExtraColumns) {
            QJsonObject obj;
            obj.insert(QStringLiteral("key"), QString::fromUtf8(col.key.data(), static_cast<qsizetype>(col.key.size())));
            obj.insert(QStringLiteral("label"), QString::fromUtf8(col.label.data(), static_cast<qsizetype>(col.label.size())));
            obj.insert(QStringLiteral("category"), QString::fromUtf8(col.category.data(), static_cast<qsizetype>(col.category.size())));
            obj.insert(QStringLiteral("width"), col.width);
            obj.insert(QStringLiteral("quick"), col.quick);
            obj.insert(QStringLiteral("default_asc"), col.defaultAsc);
            obj.insert(QStringLiteral("needs_external"), col.needsExternal);
            arr.append(obj);
        }
        return QJsonDocument(arr).toJson(QJsonDocument::Compact).toStdString();
    }

    bool CMetadataExtractor::isExtraColumn(std::string_view key) {
        return std::ranges::any_of(kExtraColumns, [&](const SColumnDef& c) { return c.key == key; });
    }

    std::string CMetadataExtractor::formatPermissionBits(std::uint32_t mode) {
        static constexpr std::array<std::pair<std::uint32_t, char>, 9> kBits = {{
            {0400U, 'r'},
            {0200U, 'w'},
            {0100U, 'x'},
            {0040U, 'r'},
            {0020U, 'w'},
            {0010U, 'x'},
            {0004U, 'r'},
            {0002U, 'w'},
            {0001U, 'x'},
        }};
        std::string                                                    out;
        out.reserve(9);
        for (const auto& [mask, ch] : kBits)
            out.push_back((mode & mask) != 0 ? ch : '-');
        return out;
    }

    void CMetadataExtractor::populateFromExifObject(const QJsonObject& obj, const std::unordered_set<std::string>& want, std::unordered_map<std::string, std::string>& out) {
        const auto put = [&](const std::string& key, std::string val) {
            if (!val.empty() && want.contains(key))
                out[key] = std::move(val);
        };
        if (want.contains("dimensions")) {
            const std::string w = jsonFieldStr(obj, {"ImageWidth", "ExifImageWidth"});
            const std::string h = jsonFieldStr(obj, {"ImageHeight", "ExifImageHeight"});
            if (!w.empty() && !h.empty())
                put("dimensions", std::format("{} x {}", w, h));
        }
        put("mime_type", jsonFieldStr(obj, {"MIMEType"}));
        put("date_taken", jsonFieldStr(obj, {"DateTimeOriginal", "CreateDate", "MediaCreateDate"}));
        put("camera_make", jsonFieldStr(obj, {"Make"}));
        put("camera_model", jsonFieldStr(obj, {"Model"}));
        put("camera_id", jsonFieldStr(obj, {"SerialNumber", "InternalSerialNumber", "CameraID", "BodySerialNumber", "UniqueCameraModel"}));
        put("iso", jsonFieldStr(obj, {"ISO", "ISOSpeedRatings"}));
        const std::string fnum = jsonFieldStr(obj, {"FNumber", "Aperture", "ApertureValue"});
        if (!fnum.empty())
            put("aperture", (fnum.starts_with('f') || fnum.starts_with('F')) ? fnum : ("f/" + fnum));
        put("exposure_time", jsonFieldStr(obj, {"ExposureTime", "ShutterSpeed", "ShutterSpeedValue"}));
        put("focal_length", jsonFieldStr(obj, {"FocalLength"}));
        put("lens_model", jsonFieldStr(obj, {"LensModel", "LensID", "Lens"}));
        put("flash", jsonFieldStr(obj, {"Flash"}));
        if (want.contains("gps")) {
            const std::string pos = jsonFieldStr(obj, {"GPSPosition"});
            if (!pos.empty()) {
                put("gps", pos);
            } else {
                const std::string lat = jsonFieldStr(obj, {"GPSLatitude"});
                const std::string lon = jsonFieldStr(obj, {"GPSLongitude"});
                if (!lat.empty() && !lon.empty())
                    put("gps", std::format("{}, {}", lat, lon));
            }
        }
        put("color_space", jsonFieldStr(obj, {"ColorSpace"}));
        put("orientation", jsonFieldStr(obj, {"Orientation"}));
        put("duration", jsonFieldStr(obj, {"Duration", "MediaDuration"}));
        put("bitrate", jsonFieldStr(obj, {"AvgBitrate", "AudioBitrate", "VideoBitrate"}));
        put("frame_rate", jsonFieldStr(obj, {"VideoFrameRate"}));
        put("video_codec", jsonFieldStr(obj, {"VideoCodec", "CompressorID", "CompressorName"}));
        put("audio_codec", jsonFieldStr(obj, {"AudioFormat", "AudioCodec", "AudioEncoding"}));
        put("title", jsonFieldStr(obj, {"Title"}));
        put("artist", jsonFieldStr(obj, {"Artist", "AlbumArtist", "Composer"}));
        put("album", jsonFieldStr(obj, {"Album"}));
        put("genre", jsonFieldStr(obj, {"Genre"}));
        put("track", jsonFieldStr(obj, {"Track", "TrackNumber"}));
        put("year", jsonFieldStr(obj, {"Year", "ContentCreateDate"}));
        put("author", jsonFieldStr(obj, {"Author", "Creator"}));
        put("pages", jsonFieldStr(obj, {"PageCount", "Pages"}));
        put("creator_tool", jsonFieldStr(obj, {"CreatorTool", "Software", "Producer", "Application"}));
    }

    CMetadataExtractor::TMetadataBatch CMetadataExtractor::extractBatch(const std::vector<std::string>& paths, const std::vector<std::string>& requested) {
        return extractBatch(paths, requested, []() { return false; });
    }

    CMetadataExtractor::TMetadataBatch CMetadataExtractor::extractBatch(const std::vector<std::string>& paths, const std::vector<std::string>& requested,
                                                                        std::function_ref<bool()> cancelled) {
        TMetadataBatch result;
        if (paths.empty() || requested.empty() || cancelled())
            return result;

        const std::unordered_set<std::string> want(requested.begin(), requested.end());
        const bool needsStat = want.contains("extension") || want.contains("created") || want.contains("accessed") || want.contains("permissions") || want.contains("owner") ||
            want.contains("group") || want.contains("symlink_target") || want.contains("links") || want.contains("inode") || want.contains("dimensions");
        const bool needsExternal = std::ranges::any_of(kExtraColumns, [&](const SColumnDef& c) { return c.needsExternal && want.contains(std::string(c.key)); });

        std::unordered_map<std::uint32_t, std::string> uidCache;
        std::unordered_map<std::uint32_t, std::string> gidCache;
        std::vector<std::string>                       regularFiles;

        for (const std::string& p : paths) {
            if (cancelled())
                return {};
            struct stat st{};
            if (::lstat(p.c_str(), &st) != 0)
                continue;
            if (S_ISREG(st.st_mode))
                regularFiles.push_back(p);
            if (!needsStat)
                continue;
            auto& map = result[p];
            if (want.contains("extension") && !S_ISDIR(st.st_mode)) {
                std::string ext = CFileClassifier::extension(std::filesystem::path(p).filename().string());
                if (!ext.empty()) {
                    for (char& c : ext)
                        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
                    map["extension"] = std::move(ext);
                }
            }
            if (want.contains("created")) {
                struct statx sx{};
                if (::statx(AT_FDCWD, p.c_str(), AT_SYMLINK_NOFOLLOW, STATX_BTIME, &sx) == 0 && (sx.stx_mask & STATX_BTIME) != 0 && sx.stx_btime.tv_sec > 0)
                    map["created"] = formatTimestamp(static_cast<std::int64_t>(sx.stx_btime.tv_sec));
            }
            if (want.contains("accessed"))
                map["accessed"] = formatTimestamp(static_cast<std::int64_t>(st.st_atim.tv_sec));
            if (want.contains("dimensions") && S_ISREG(st.st_mode)) {
                const std::string ext = CFileClassifier::extension(std::filesystem::path(p).filename().string());
                if (CFileClassifier::isImageExt(ext)) {
                    QImageReader reader(QString::fromStdString(p));
                    if (const QSize sz = reader.size(); sz.isValid() && sz.width() > 0 && sz.height() > 0)
                        map["dimensions"] = std::format("{} x {}", sz.width(), sz.height());
                }
            }
            if (want.contains("permissions"))
                map["permissions"] = formatPermissionBits(static_cast<std::uint32_t>(st.st_mode));
            if (want.contains("owner")) {
                auto [it, inserted] = uidCache.try_emplace(st.st_uid);
                if (inserted)
                    it->second = userName(st.st_uid);
                map["owner"] = it->second;
            }
            if (want.contains("group")) {
                auto [it, inserted] = gidCache.try_emplace(st.st_gid);
                if (inserted)
                    it->second = groupName(st.st_gid);
                map["group"] = it->second;
            }
            if (want.contains("symlink_target") && S_ISLNK(st.st_mode)) {
                std::error_code ec;
                const auto      target = std::filesystem::read_symlink(p, ec);
                if (!ec)
                    map["symlink_target"] = target.string();
            }
            if (want.contains("links"))
                map["links"] = std::to_string(st.st_nlink);
            if (want.contains("inode"))
                map["inode"] = std::to_string(st.st_ino);
        }

        if (needsExternal && !regularFiles.empty() && !cancelled()) {
            if (const auto bin = which("exiftool")) {
                constexpr std::size_t kExifChunkSize = 64;
                for (std::size_t offset = 0; offset < regularFiles.size(); offset += kExifChunkSize) {
                    if (cancelled())
                        return {};
                    QStringList       qArgs{QStringLiteral("-j"), QStringLiteral("-q"), QStringLiteral("-q"), QStringLiteral("--")};
                    const std::size_t end = std::min(regularFiles.size(), offset + kExifChunkSize);
                    for (std::size_t idx = offset; idx < end; ++idx)
                        qArgs << QString::fromStdString(regularFiles[idx]);

                    QProcess proc;
                    proc.setProgram(QString::fromStdString(bin->string()));
                    proc.setArguments(qArgs);
                    proc.setStandardErrorFile(QProcess::nullDevice());
                    proc.start();
                    if (!proc.waitForStarted(3000))
                        continue;
                    bool aborted = false;
                    for (int waited = 0; waited < 15000; waited += 50) {
                        if (proc.waitForFinished(50))
                            break;
                        if (cancelled()) {
                            proc.kill();
                            proc.waitForFinished(1000);
                            aborted = true;
                            break;
                        }
                    }
                    if (aborted)
                        return {};
                    if (proc.state() != QProcess::NotRunning) {
                        proc.kill();
                        proc.waitForFinished(1000);
                        continue;
                    }
                    if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0)
                        continue;

                    const QJsonDocument doc = QJsonDocument::fromJson(proc.readAllStandardOutput());
                    if (!doc.isArray())
                        continue;
                    for (const QJsonValue& val : doc.array()) {
                        if (!val.isObject())
                            continue;
                        const QJsonObject obj = val.toObject();
                        const QString     src = obj.value(QStringLiteral("SourceFile")).toString();
                        if (src.isEmpty())
                            continue;
                        populateFromExifObject(obj, want, result[src.toStdString()]);
                    }
                }
            }
        }

        return result;
    }

    void CMetadataExtractor::startExtractBatch(std::vector<std::string> paths, std::vector<std::string> requested, std::function<bool()> cancelled,
                                               std::move_only_function<void(TMetadataBatch)> onFinished) {
        runInteractive([paths = std::move(paths), requested = std::move(requested), cancelled = std::move(cancelled), onFinished = std::move(onFinished)]() mutable {
            if (cancelled && cancelled())
                return;
            std::unordered_set<std::string> want;
            bool                            needsExternal = false;
            std::vector<std::string>        statRequested;
            for (const std::string& key : requested) {
                for (const SColumnDef& c : kExtraColumns) {
                    if (c.key == key) {
                        want.insert(key);
                        if (c.needsExternal)
                            needsExternal = true;
                        else
                            statRequested.push_back(key);
                        break;
                    }
                }
            }
            if (want.empty()) {
                if (onFinished)
                    onFinished({});
                return;
            }

            auto           isCancelled = [&]() { return cancelled && cancelled(); };
            TMetadataBatch result      = statRequested.empty() ? TMetadataBatch{} : extractBatch(paths, statRequested, isCancelled);
            if (isCancelled())
                return;

            if (!needsExternal) {
                if (onFinished)
                    onFinished(std::move(result));
                return;
            }

            const auto exifBin = which("exiftool");
            if (!exifBin) {
                if (onFinished)
                    onFinished(std::move(result));
                return;
            }

            std::vector<std::string> regularFiles;
            for (const std::string& p : paths) {
                if (isCancelled())
                    return;
                struct stat st{};
                if (::lstat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode))
                    regularFiles.push_back(p);
            }
            if (regularFiles.empty()) {
                if (onFinished)
                    onFinished(std::move(result));
                return;
            }

            auto state             = std::make_shared<SAsyncExifState>();
            state->exiftoolProgram = QString::fromStdString(exifBin->string());
            state->want            = std::move(want);
            state->regularFiles    = std::move(regularFiles);
            state->result          = std::move(result);
            state->cancelled       = std::move(cancelled);
            state->onFinished      = std::move(onFinished);
            runNextExifChunk(std::move(state));
        });
    }

} // namespace loaf
