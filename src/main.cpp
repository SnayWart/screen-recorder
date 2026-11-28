#include <QApplication>
#include <csignal>
#include <cstring>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <atomic>
#include <string>
#include "gui_window.h"
#include "recorder_engine.h"

static std::atomic<bool> headless_stop{false};

static void handle_headless_signal(int) {
    headless_stop = true;
}

static std::string get_pid_file_path() {
    return "/tmp/screen-recorder-" + std::to_string(getuid()) + ".pid";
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
    std::string pid_file = get_pid_file_path();
    FILE *f = fopen(pid_file.c_str(), "r");
    if (f) {
        pid_t pid = 0;
        if (fscanf(f, "%d", &pid) == 1 && pid > 0) {
            fclose(f);
            if (kill(pid, 0) == 0) {
                kill(pid, SIGUSR1);
                return 0;
            }
        } else {
            fclose(f);
        }
        unlink(pid_file.c_str());
    }

    pid_t child = fork();
    if (child < 0) {
        return 1;
    }
    if (child > 0) {
        return 0;
    }

    setsid();
    int devnull = open("/dev/null", O_RDWR);
    if (devnull >= 0) {
        dup2(devnull, STDIN_FILENO);
        dup2(devnull, STDOUT_FILENO);
        dup2(devnull, STDERR_FILENO);
        close(devnull);
    }

    FILE *pf = fopen(pid_file.c_str(), "w");
    if (pf) {
        fprintf(pf, "%d\n", getpid());
        fclose(pf);
    }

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
        unlink(pid_file.c_str());
        system("notify-send -a 'Screen Recorder' -i dialog-error 'Screen Recorder' 'Ошибка запуска записи' 2>/dev/null &");
        return 1;
    }

    system("notify-send -a 'Screen Recorder' -i media-record 'Screen Recorder' '● Запись началась (75 FPS, CRF 22)' 2>/dev/null &");

    while (!headless_stop && engine.is_recording()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    engine.stop();
    unlink(pid_file.c_str());

    std::string notify_stop = "notify-send -a 'Screen Recorder' -i media-playback-stop 'Screen Recorder' '■ Запись сохранена в Videos' 2>/dev/null &";
    system(notify_stop.c_str());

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
