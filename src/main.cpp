#include "wcam_app/camera_sources.hpp"

#include <gst/gst.h>

#include <charconv>
#include <iostream>
#include <string>
#include <system_error>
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
           << "  --input get                    List available video sources\n"
           << "  --input set <INDEX>            Select a listed source\n"
           << "  --resolution get               List simulated supported resolutions\n"
           << "  --resolution set <WIDTHxHEIGHT> Request a supported resolution\n"
           << "  --flip-vertically              Request a vertical flip\n"
           << "  --flip-horizontally            Request a horizontal flip\n"
           << "  --invert                       Request color inversion\n"
           << "\n"
           << "Supported simulated resolutions: 320x240 and 640x480.\n"
           << "Input indexes are 1-based; without --input set, the first source is used.\n"
           << "With no options, a normal preview would use the camera's default settings.\n"
           << "This prototype reports intended actions; it does not capture or process video.\n";
}

int print_error(const std::string& message)
{
    std::cerr << "Error: " << message << "\n\n";
    print_help(std::cerr);
    return 2;
}

bool parse_input_index(const std::string& value, std::size_t& index)
{
    std::size_t one_based_index = 0;
    const auto result = std::from_chars(
        value.data(),
        value.data() + value.size(),
        one_based_index);

    if (result.ec != std::errc{}
        || result.ptr != value.data() + value.size()
        || one_based_index == 0) {
        return false;
    }

    index = one_based_index - 1;
    return true;
}

bool discover_camera_sources(
    std::vector<wcam_app::CameraSourceInfo>& sources)
{
    std::string error;
    if (!wcam_app::discover_camera_sources(sources, error)) {
        std::cerr << "Error: " << error << '\n';
        return false;
    }
    return true;
}

std::string describe_camera_source(const wcam_app::CameraSourceInfo& source)
{
    std::string description = source.display_name;
    if (!source.device_path.empty()) {
        description += " [device path: " + source.device_path + "]";
    }
    return description;
}

std::string list_camera_sources(
    const std::vector<wcam_app::CameraSourceInfo>& sources)
{
    std::string output = "Available camera inputs:";
    if (sources.empty()) {
        return output
            + "\nNo camera input sources found."
            + "\nIf /dev/video* nodes exist, check camera access permissions "
              "(for example, membership in the video group) and that the "
              "GStreamer video4linux2 plugin is installed.";
    }

    for (std::size_t index = 0; index < sources.size(); ++index) {
        output += "\n  " + std::to_string(index + 1) + ": "
            + describe_camera_source(sources[index]);
    }
    return output;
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

    gst_init(&argc, &argv);

    if (argc == 1) {
        std::vector<wcam_app::CameraSourceInfo> sources;
        if (!discover_camera_sources(sources)) {
            return 2;
        }
        if (sources.empty()) {
            return print_error(
                "No camera input sources were found. Connect a camera or run "
                "'--input get' to inspect available sources.");
        }

        std::cout << "Would start a normal camera preview using the camera's "
                     "default settings and first available input: "
                  << describe_camera_source(sources.front())
                  << " (not implemented yet).\n";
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
        } else if (argument == "--input") {
            if (i + 1 >= argc || argv[i + 1][0] == '-') {
                return print_error(
                    "Expected 'get' or 'set <INDEX>' after --input.");
            }

            const std::string operation(argv[++i]);
            if (operation != "get" && operation != "set") {
                return print_error(
                    "Unknown input action '" + operation
                    + "'. Use 'get' or 'set <INDEX>'.");
            }

            std::size_t selected_index = 0;
            std::string requested_index;
            if (operation == "set") {
                if (i + 1 >= argc || argv[i + 1][0] == '-') {
                    return print_error("Expected a list index after '--input set'.");
                }

                requested_index = argv[++i];
                if (!parse_input_index(requested_index, selected_index)) {
                    return print_error(
                        "Input index must be a positive number from '--input get'.");
                }
            }

            std::vector<wcam_app::CameraSourceInfo> sources;
            if (!discover_camera_sources(sources)) {
                return 2;
            }

            if (operation == "get") {
                actions.push_back(list_camera_sources(sources));
            } else {
                if (sources.empty()) {
                    return print_error(
                        "No camera input sources were found. Run '--input get' "
                        "to inspect available sources.");
                }
                if (selected_index >= sources.size()) {
                    return print_error(
                        "Input index '" + requested_index
                        + "' is not in the current camera list. Run '--input get'.");
                }

                actions.emplace_back(
                    "Would select camera input " + requested_index + ": "
                    + describe_camera_source(sources[selected_index])
                    + " (preview not implemented yet).");
            }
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
