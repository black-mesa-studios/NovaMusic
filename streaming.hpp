#pragma once
#include <fcntl.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

extern char** environ;

constexpr ma_uint32 STREAM_RATE = 48000;
constexpr ma_uint64 STREAM_FRAME = 4;

struct StreamState {
    std::atomic<bool> finished{false};
};

inline pid_t spawn_process(std::vector<std::string> args, int in, int out) {
    std::vector<char*> argv;
    for (auto& a : args) argv.push_back(a.data());
    argv.push_back(nullptr);

    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    if (in >= 0) posix_spawn_file_actions_adddup2(&fa, in, STDIN_FILENO);
    if (out >= 0) posix_spawn_file_actions_adddup2(&fa, out, STDOUT_FILENO);

    pid_t pid = -1;
    if (posix_spawnp(&pid, argv[0], &fa, nullptr, argv.data(), environ) != 0) pid = -1;
    posix_spawn_file_actions_destroy(&fa);
    return pid;
}

inline bool wait_ok(pid_t pid) {
    if (pid < 0) return false;
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) return false;
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

inline bool stream_download(const std::string& url,
                            const std::filesystem::path& pcm,
                            const std::filesystem::path& mp3) {
    const std::string part = mp3.string() + ".part";
    int fds[2];
    if (pipe2(fds, O_CLOEXEC) != 0) return false;

    pid_t ytdlp = spawn_process(
        {"yt-dlp", "--no-playlist", "-f", "bestaudio[ext=webm]/bestaudio",
         "-o", "-", "--", url}, -1, fds[1]);
    pid_t ffmpeg = spawn_process(
        {"ffmpeg", "-nostdin", "-loglevel", "error", "-y", "-i", "pipe:0",
         "-vn", "-ar", std::to_string(STREAM_RATE), "-ac", "2",
         "-f", "s16le", "-flush_packets", "1", pcm.string(),
         "-vn", "-f", "mp3", part}, fds[0], -1);
    close(fds[0]);
    close(fds[1]);

    const bool a = wait_ok(ytdlp);
    const bool b = wait_ok(ffmpeg);

    std::error_code ec;
    if (a && b) {
        std::filesystem::rename(part, mp3, ec);
        if (!ec) return true;
    }
    std::filesystem::remove(part, ec);
    return false;
}

class PcmStream {
public:
    PcmStream(const std::filesystem::path& path, std::shared_ptr<StreamState> s)
        : state(std::move(s)) {
        static ma_data_source_vtable vtable = {
            on_read, on_seek, on_format, on_cursor, on_length, nullptr, 0};
        ma_data_source_config config = ma_data_source_config_init();
        config.vtable = &vtable;
        inited = ma_data_source_init(&config, &data.base) == MA_SUCCESS;
        data.self = this;
        fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    }
    ~PcmStream() {
        if (inited) ma_data_source_uninit(&data.base);
        if (fd >= 0) close(fd);
    }
    PcmStream(const PcmStream&) = delete;
    PcmStream& operator=(const PcmStream&) = delete;

    bool ok() const { return inited && fd >= 0; }
    ma_data_source* source() { return &data.base; }

private:
    struct Data { ma_data_source_base base; PcmStream* self; } data{};
    std::shared_ptr<StreamState> state;
    std::atomic<ma_uint64> cursor{0};
    int fd = -1;
    bool inited = false;

    static PcmStream* from(ma_data_source* ds) {
        return reinterpret_cast<Data*>(ds)->self;
    }
    ma_uint64 available() const {
        struct stat st{};
        return fstat(fd, &st) == 0 ? st.st_size / STREAM_FRAME : 0;
    }
    static ma_result on_read(ma_data_source* ds, void* out, ma_uint64 count,
                         ma_uint64* read) {
    PcmStream* s = from(ds);

    const ma_uint64 available = s->available();
    const ma_uint64 cursor = s->cursor.load();

    if (cursor >= available) {
        if (read) *read = 0;

        if (s->state->finished.load()) {
            return MA_AT_END;
        }

        return MA_SUCCESS;
    }

    const ma_uint64 framesToRead =
        std::min(count, available - cursor);

    ssize_t n = pread(
        s->fd,
        out,
        framesToRead * STREAM_FRAME,
        cursor * STREAM_FRAME
    );

    if (n < 0) {
        if (read) *read = 0;
        return MA_ERROR;
    }

    ma_uint64 frames = static_cast<ma_uint64>(n) / STREAM_FRAME;
    s->cursor.fetch_add(frames);

    if (read) *read = frames;

    return frames > 0 ? MA_SUCCESS : MA_AT_END;
}
    static ma_result on_seek(ma_data_source* ds, ma_uint64 frame) {
        from(ds)->cursor = frame;
        return MA_SUCCESS;
    }
    static ma_result on_format(ma_data_source*, ma_format* format,
                               ma_uint32* channels, ma_uint32* rate,
                               ma_channel* map, size_t cap) {
        if (format) *format = ma_format_s16;
        if (channels) *channels = 2;
        if (rate) *rate = STREAM_RATE;
        if (map) ma_channel_map_init_standard(ma_standard_channel_map_default,
                                              map, cap, 2);
        return MA_SUCCESS;
    }
    static ma_result on_cursor(ma_data_source* ds, ma_uint64* out) {
        *out = from(ds)->cursor.load();
        return MA_SUCCESS;
    }
    static ma_result on_length(ma_data_source* ds, ma_uint64* out) {
        *out = from(ds)->available();
        return MA_SUCCESS;
    }
};
