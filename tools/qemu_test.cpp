#include <zlib.h>

#include <array>
#include <cerrno>
#include <chrono>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

namespace
{
struct Check
{
    const char *name;
    bool passed;
};

void sleep_ms(unsigned milliseconds)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
}

bool write_all(int fd, const std::string &text)
{
    const char *data = text.data();
    std::size_t remaining = text.size();
    while (remaining)
    {
        const ssize_t count = write(fd, data, remaining);
        if (count < 0 && errno == EINTR)
            continue;
        if (count <= 0)
            return false;
        data += count;
        remaining -= static_cast<std::size_t>(count);
    }
    return true;
}

std::string read_text(const std::string &path)
{
    std::ifstream input(path);
    return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

bool contains(const std::string &text, const char *needle)
{
    return text.find(needle) != std::string::npos;
}

void cleanup(const std::string &directory, const std::array<std::string, 5> &files)
{
    for (const std::string &path : files)
        unlink(path.c_str());
    rmdir(directory.c_str());
}

std::string read_ppm_token(std::istream &input)
{
    std::string token;
    char ch;
    while (input.get(ch))
    {
        if (std::isspace(static_cast<unsigned char>(ch)))
            continue;
        if (ch == '#')
        {
            std::string ignored;
            std::getline(input, ignored);
            continue;
        }
        token.push_back(ch);
        break;
    }

    while (input.get(ch))
    {
        if (std::isspace(static_cast<unsigned char>(ch)))
        {
            if (ch == '\r' && input.peek() == '\n')
                input.get();
            break;
        }
        token.push_back(ch);
    }
    return token;
}

bool read_ppm(const std::string &path, unsigned &width, unsigned &height,
              std::vector<std::uint8_t> &pixels)
{
    std::ifstream input(path, std::ios::binary);
    if (!input || read_ppm_token(input) != "P6")
        return false;

    try
    {
        width = static_cast<unsigned>(std::stoul(read_ppm_token(input)));
        height = static_cast<unsigned>(std::stoul(read_ppm_token(input)));
        if (read_ppm_token(input) != "255" || width == 0 || height == 0 || width > 10000 ||
            height > 10000)
            return false;
    }
    catch (const std::exception &)
    {
        return false;
    }

    const std::size_t row_size = static_cast<std::size_t>(width) * 3;
    if (row_size / 3 != width || static_cast<std::size_t>(height) > SIZE_MAX / row_size)
        return false;
    pixels.resize(row_size * height);
    input.read(reinterpret_cast<char *>(pixels.data()),
               static_cast<std::streamsize>(pixels.size()));
    return input.gcount() == static_cast<std::streamsize>(pixels.size());
}

void write_be32(std::ostream &output, std::uint32_t value)
{
    const std::array<char, 4> bytes = {
        static_cast<char>(value >> 24),
        static_cast<char>(value >> 16),
        static_cast<char>(value >> 8),
        static_cast<char>(value),
    };
    output.write(bytes.data(), bytes.size());
}

bool write_png_chunk(std::ostream &output, const char type[4], const std::uint8_t *data,
                     std::size_t size)
{
    if (size > UINT32_MAX || size > UINT_MAX)
        return false;
    write_be32(output, static_cast<std::uint32_t>(size));
    output.write(type, 4);
    if (size)
        output.write(reinterpret_cast<const char *>(data), static_cast<std::streamsize>(size));

    uLong checksum = crc32(0L, Z_NULL, 0);
    checksum = crc32(checksum, reinterpret_cast<const Bytef *>(type), 4);
    checksum = crc32(checksum, data, static_cast<uInt>(size));
    write_be32(output, static_cast<std::uint32_t>(checksum));
    return output.good();
}

bool write_png(const std::string &path, unsigned width, unsigned height,
               const std::vector<std::uint8_t> &pixels)
{
    const std::size_t row_size = static_cast<std::size_t>(width) * 3;
    if (height > SIZE_MAX / (row_size + 1))
        return false;
    std::vector<std::uint8_t> scanlines((row_size + 1) * height);
    for (unsigned y = 0; y < height; ++y)
    {
        const std::size_t output_offset = static_cast<std::size_t>(y) * (row_size + 1);
        scanlines[output_offset] = 0;
        std::memcpy(scanlines.data() + output_offset + 1,
                    pixels.data() + static_cast<std::size_t>(y) * row_size, row_size);
    }

    uLongf compressed_size = compressBound(static_cast<uLong>(scanlines.size()));
    std::vector<std::uint8_t> compressed(compressed_size);
    if (compress2(compressed.data(), &compressed_size, scanlines.data(),
                  static_cast<uLong>(scanlines.size()), Z_BEST_SPEED) != Z_OK)
        return false;
    compressed.resize(compressed_size);

    std::ofstream output(path, std::ios::binary);
    if (!output)
        return false;
    static constexpr std::array<char, 8> signature = {'\x89', 'P',  'N',    'G',
                                                      '\r',   '\n', '\x1A', '\n'};
    output.write(signature.data(), signature.size());

    std::array<std::uint8_t, 13> ihdr = {};
    ihdr[0] = static_cast<std::uint8_t>(width >> 24);
    ihdr[1] = static_cast<std::uint8_t>(width >> 16);
    ihdr[2] = static_cast<std::uint8_t>(width >> 8);
    ihdr[3] = static_cast<std::uint8_t>(width);
    ihdr[4] = static_cast<std::uint8_t>(height >> 24);
    ihdr[5] = static_cast<std::uint8_t>(height >> 16);
    ihdr[6] = static_cast<std::uint8_t>(height >> 8);
    ihdr[7] = static_cast<std::uint8_t>(height);
    ihdr[8] = 8;
    ihdr[9] = 2;

    return write_png_chunk(output, "IHDR", ihdr.data(), ihdr.size()) &&
           write_png_chunk(output, "IDAT", compressed.data(), compressed.size()) &&
           write_png_chunk(output, "IEND", nullptr, 0) && output.good();
}

bool wait_for_child(pid_t child, int &status, unsigned timeout_ms)
{
    for (unsigned elapsed = 0; elapsed < timeout_ms; elapsed += 50)
    {
        const pid_t result = waitpid(child, &status, WNOHANG);
        if (result == child)
            return true;
        if (result < 0 && errno != EINTR)
            return false;
        sleep_ms(50);
    }
    return false;
}
} // namespace

int main(int argc, char **argv)
{
    const char *image = argc > 1 ? argv[1] : "build/proos.img";
    std::array<char, 32> directory_template{};
    std::strcpy(directory_template.data(), "/tmp/proos-qemu-XXXXXX");
    char *created_directory = mkdtemp(directory_template.data());
    if (!created_directory)
    {
        std::perror("mkdtemp");
        return 1;
    }
    const std::string directory(created_directory);
    const std::array<std::string, 5> files = {
        directory + "/mon.in",     directory + "/mon.out",  directory + "/screen.ppm",
        directory + "/serial.log", directory + "/qemu.err",
    };

    if (mkfifo(files[0].c_str(), 0600) != 0 || mkfifo(files[1].c_str(), 0600) != 0)
    {
        std::perror("mkfifo");
        cleanup(directory, files);
        return 1;
    }
    const int monitor_input = open(files[0].c_str(), O_RDWR | O_NONBLOCK);
    const int monitor_output = open(files[1].c_str(), O_RDWR | O_NONBLOCK);
    if (monitor_input < 0 || monitor_output < 0)
    {
        std::perror("open monitor fifo");
        if (monitor_input >= 0)
            close(monitor_input);
        if (monitor_output >= 0)
            close(monitor_output);
        cleanup(directory, files);
        return 1;
    }

    const pid_t child = fork();
    if (child < 0)
    {
        std::perror("fork");
        close(monitor_input);
        close(monitor_output);
        cleanup(directory, files);
        return 1;
    }
    if (child == 0)
    {
        const int serial = open(files[3].c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
        const int errors = open(files[4].c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
        if (serial < 0 || errors < 0)
            _exit(126);
        dup2(serial, STDOUT_FILENO);
        dup2(errors, STDERR_FILENO);
        close(serial);
        close(errors);

        const std::string monitor = "pipe:" + directory + "/mon";
        const char *qemu = std::getenv("QEMU");
        if (!qemu || !*qemu)
            qemu = "qemu-system-i386";
        execlp(qemu, qemu, "-m", "256", "-vga", "none", "-device", "virtio-gpu-pci", "-device",
               "e1000,netdev=net0", "-netdev", "user,id=net0", "-drive",
               (std::string("format=raw,file=") + image).c_str(), "-display", "none", "-serial",
               "stdio", "-monitor", monitor.c_str(), "-d", "guest_errors,cpu_reset", "-no-reboot",
               "-no-shutdown", static_cast<char *>(nullptr));
        _exit(127);
    }

    bool monitor_ok = true;
    sleep_ms(2500);
    for (int move = 0; move < 15; ++move)
    {
        monitor_ok = write_all(monitor_input, "mouse_move 6 -4\n");
        if (!monitor_ok)
            break;
        sleep_ms(50);
    }
    if (monitor_ok)
    {
        monitor_ok = write_all(monitor_input, "screendump " + files[2] + "\nquit\n");
    }
    close(monitor_input);

    int status = 0;
    const bool exited = wait_for_child(child, status, 6000);
    if (!exited)
    {
        kill(child, SIGKILL);
        waitpid(child, &status, 0);
    }

    char monitor_data[4096];
    while (read(monitor_output, monitor_data, sizeof(monitor_data)) > 0)
    {
    }
    close(monitor_output);

    const std::string serial = read_text(files[3]);
    const std::string errors = read_text(files[4]);
    struct stat screenshot_info = {};
    const bool screenshot_exists =
        stat(files[2].c_str(), &screenshot_info) == 0 && screenshot_info.st_size > 1000;
    unsigned width = 0;
    unsigned height = 0;
    std::vector<std::uint8_t> pixels;
    const bool png_written = screenshot_exists && read_ppm(files[2], width, height, pixels) &&
                             write_png("build/qemu_test.png", width, height, pixels);

    const std::array<Check, 10> checks = {{
        {"PIT 250 Hz preserved", contains(serial, "pit.driver: preserving kernel PIT at 250+ Hz")},
        {"Virtio-GPU 2D ready", contains(serial, "virtio-gpu: 2D driver ready")},
        {"Double-buffered scanout",
         contains(serial, "virtio-gpu: double-buffered scanout enabled")},
        {"No Virtio queue timeout", !contains(serial, "queue submit timed out")},
        {"No descriptor mismatch", !contains(serial, "descriptor id mismatch")},
        {"e1000 link up", contains(serial, "e1000: link up")},
        {"DHCP lease configured", contains(serial, "netd: DHCP lease configured")},
        {"No kernel ERROR logs", !contains(serial, " ERROR (")},
        {"No CPU triple fault", !contains(errors, "Triple fault")},
        {"Screenshot captured", png_written},
    }};

    bool all_passed = monitor_ok && exited && WIFEXITED(status) && WEXITSTATUS(status) == 0;
    for (const Check &check : checks)
    {
        std::printf("[%s] %s\n", check.passed ? "PASS" : "FAIL", check.name);
        all_passed = all_passed && check.passed;
    }
    if (png_written)
        std::printf("[INFO] Saved build/qemu_test.png (%ux%u)\n", width, height);
    if (!monitor_ok)
        std::fprintf(stderr, "QEMU monitor command failed\n");
    if (!exited)
        std::fprintf(stderr, "QEMU did not exit before timeout\n");
    if (!all_passed)
    {
        std::puts("=== SERIAL LOG ===");
        std::fputs(serial.c_str(), stdout);
        std::puts("=== QEMU STDERR ===");
        std::fputs(errors.c_str(), stderr);
    }

    cleanup(directory, files);
    return all_passed ? 0 : 1;
}
