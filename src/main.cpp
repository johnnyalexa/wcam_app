#include <iostream>
#include <string>
#include <vector>

namespace {

bool is_supported_resolution(const std::string& resolution)
{
    return resolution == "320x240" || resolution == "640x480";
}

std::string normalize_resolution(std::string resolution)
{
    for (char& character : resolution) {
        if (character == 'X') {
            character = 'x';
        }
    }
    return resolution;
}

void print_help(std::ostream& output)
{
    output << "Usage: wcam_app [OPTIONS]\n"
           << "\n"
           << "Options:\n"
           << "  --help                         Print this help and exit\n"
           << "  --resolution get               List simulated supported resolutions\n"
           << "  --resolution set <WIDTHxHEIGHT> Request a supported resolution\n"
           << "  --flip-vertically              Request a vertical flip\n"
           << "  --flip-horizontally            Request a horizontal flip\n"
           << "  --invert                       Request color inversion\n"
           << "\n"
           << "Supported simulated resolutions: 320x240 and 640x480.\n"
           << "With no options, a normal preview would use the camera's default settings.\n"
           << "This prototype reports intended actions; it does not capture or process video.\n";
}

int print_error(const std::string& message)
{
    std::cerr << "Error: " << message << "\n\n";
    print_help(std::cerr);
    return 2;
}

}

int main(int argc, char* argv[])
{
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--help") {
            print_help(std::cout);
            return 0;
        }
    }

    if (argc == 1) {
        std::cout << "Would start a normal camera preview using the camera's "
                     "default settings (not implemented yet).\n";
        return 0;
    }

    std::vector<std::string> actions;
    for (int i = 1; i < argc; ++i) {
        const std::string argument(argv[i]);

        if (argument == "--flip-vertically") {
            actions.emplace_back(
                "Would flip the camera preview vertically (not implemented yet).");
        } else if (argument == "--flip-horizontally") {
            actions.emplace_back(
                "Would flip the camera preview horizontally (not implemented yet).");
        } else if (argument == "--invert") {
            actions.emplace_back(
                "Would invert the camera preview colors (not implemented yet).");
        } else if (argument == "--resolution") {
            if (i + 1 >= argc || argv[i + 1][0] == '-') {
                return print_error(
                    "Expected 'get' or 'set <WIDTHxHEIGHT>' after --resolution.");
            }

            const std::string operation(argv[++i]);
            if (operation == "get") {
                actions.emplace_back(
                    "Supported resolutions (simulated; camera capabilities are "
                    "not queried):\n  320x240\n  640x480");
            } else if (operation == "set") {
                if (i + 1 >= argc || argv[i + 1][0] == '-') {
                    return print_error(
                        "Expected a resolution after '--resolution set'.");
                }

                std::string resolution = normalize_resolution(argv[++i]);
                if (!is_supported_resolution(resolution)) {
                    return print_error(
                        "Unsupported resolution '" + resolution
                        + "'. Choose 320x240 or 640x480.");
                }

                actions.emplace_back(
                    "Would request camera resolution " + resolution
                    + " (not applied yet).");
            } else {
                return print_error(
                    "Unknown resolution action '" + operation
                    + "'. Use 'get' or 'set <WIDTHxHEIGHT>'.");
            }
        } else {
            return print_error("Unknown option '" + argument + "'.");
        }
    }

    for (const std::string& action : actions) {
        std::cout << action << '\n';
    }
    return 0;
}
