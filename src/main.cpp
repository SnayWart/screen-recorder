#include <QApplication>
#include <csignal>
#include <cstring>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <fcntl.h>
#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <atomic>
#include <string>
#include "gui_window.h"
#include "recorder_engine.h"
#include "pid_utils.h"
#include "thread_utils.h"

static std::atomic<bool> headless_stop{false};

static void handle_headless_signal(int) {
    headless_stop = true;
}

static std::string generate_output_filename() {
    const char *home = getenv("HOME");
    std::string dir = home ? (std::string(home) + "/Videos") : "/tmp";
    mkdir(dir.c_str(), 0755);
    auto now = std::chrono::system_clock::now();
    auto in_time_t = std::chrono::system_clock::to_time_t(now);
    std::stringstream ss;
    ss << dir << "/Record_" << std::put_time(std::localtime(&in_time_t), "%Y-%m-%d_%H-%M-%S") << ".mp4";
    return ss.str();
}

static int run_toggle() {
    std::string lock_file = get_recorder_lock_file_path();
    int lock_fd = open(lock_file.c_str(), O_CREAT | O_RDWR, 0600);
    if (lock_fd >= 0) {
        flock(lock_fd, LOCK_EX);
    }

    std::string pid_file = get_recorder_pid_file_path();
    FILE *f = fopen(pid_file.c_str(), "r");
    if (f) {
        pid_t pid = 0;
        bool valid = (fscanf(f, "%d", &pid) == 1);
        fclose(f);
        if (valid && is_recorder_process_alive(pid)) {
            kill(pid, SIGUSR1);
            if (lock_fd >= 0) {
                flock(lock_fd, LOCK_UN);
                close(lock_fd);
            }
            return 0;
        }
        unlink(pid_file.c_str());
    }

    pid_t child = fork();
    if (child < 0) {
        if (lock_fd >= 0) {
            flock(lock_fd, LOCK_UN);
            close(lock_fd);
        }
        return 1;
    }
    if (child > 0) {
        write_recorder_pid_file(child);
        if (lock_fd >= 0) {
            flock(lock_fd, LOCK_UN);
            close(lock_fd);
        }
        return 0;
    }

    if (lock_fd >= 0) {
        close(lock_fd);
    }

    setsid();
    int devnull = open("/dev/null", O_RDWR);
    if (devnull >= 0) {
        dup2(devnull, STDIN_FILENO);
        dup2(devnull, STDOUT_FILENO);
        dup2(devnull, STDERR_FILENO);
        close(devnull);
    }

    set_background_thread_affinity_and_priority();
    write_recorder_pid_file(getpid());

    struct sigaction sa{};
    sa.sa_handler = handle_headless_signal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    sigaction(SIGUSR1, &sa, nullptr);
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGTERM, &sa, nullptr);

    RecorderConfig cfg;
    cfg.video.fps = 75;
    cfg.video.crf = 22;
    cfg.video.preset = "ultrafast";
    cfg.audio.capture_desktop = true;
    cfg.audio.capture_mic = false;
    cfg.mode = CaptureMode::FULL_SCREEN;
    cfg.output_path = generate_output_filename();

    RecorderEngine engine;
    if (!engine.start(cfg)) {
        remove_recorder_pid_file_if_owned(getpid());
        system("notify-send -a 'Screen Recorder' -i dialog-error 'Screen Recorder' 'Ошибка запуска записи' 2>/dev/null &");
        return 1;
    }

    system("notify-send -a 'Screen Recorder' -i media-record 'Screen Recorder' '● Запись началась (75 FPS, CRF 22)' 2>/dev/null &");

    while (!headless_stop && engine.is_recording()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    engine.stop();
    remove_recorder_pid_file_if_owned(getpid());

    system("notify-send -a 'Screen Recorder' -i media-playback-stop 'Screen Recorder' '■ Запись сохранена в Videos' 2>/dev/null &");

    return 0;
}

static void handle_signal(int) {
    QCoreApplication::quit();
}

int main(int argc, char *argv[]) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--toggle") == 0 || std::strcmp(argv[i], "-t") == 0) {
            return run_toggle();
        }
    }

    std::signal(SIGINT, handle_signal);
    std::signal(SIGTERM, handle_signal);

    QApplication app(argc, argv);
    app.setApplicationName("ScreenRecorder");
    app.setApplicationDisplayName("Экранный рекордер");

    MainWindow window;
    window.show();

    return app.exec();
}
