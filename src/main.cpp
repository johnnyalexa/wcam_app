#include "wcam_app/camera_sources.hpp"
#include "wcam_app/video_preview.hpp"

#include <gst/gst.h>

#include <charconv>
#include <iostream>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace {

std::string normalize_resolution(std::string resolution)
{
    for (char& character : resolution) {
        if (character == 'X') {
            character = 'x';
        }
    }
    return resolution;
}

std::optional<wcam_app::CameraResolution> parse_resolution(
    std::string resolution)
{
    resolution = normalize_resolution(std::move(resolution));
    const std::size_t separator = resolution.find('x');
    if (separator == std::string::npos
        || resolution.find('x', separator + 1) != std::string::npos) {
        return std::nullopt;
    }

    wcam_app::CameraResolution parsed{};
    const auto width_result = std::from_chars(
        resolution.data(),
        resolution.data() + separator,
        parsed.width);
    const auto height_result = std::from_chars(
        resolution.data() + separator + 1,
        resolution.data() + resolution.size(),
        parsed.height);
    if (width_result.ec != std::errc{}
        || width_result.ptr != resolution.data() + separator
        || height_result.ec != std::errc{}
        || height_result.ptr != resolution.data() + resolution.size()
        || parsed.width <= 0
        || parsed.height <= 0) {
        return std::nullopt;
    }
    return parsed;
}

void print_help(std::ostream& output)
{
    output << "Usage: wcam_app [OPTIONS]\n"
           << "\n"
           << "Options:\n"
           << "  --help                         Print this help and exit\n"
           << "  --input get                    List available video sources\n"
           << "  --input set <INDEX>            Preview a listed source\n"
           << "  --resolution get               List supported modes for the first source\n"
           << "  --resolution set <WIDTHxHEIGHT> Preview at a supported capture mode\n"
           << "  --flip-vertically              Flip the preview vertically\n"
           << "  --flip-horizontally            Flip the preview horizontally\n"
           << "  --invert                       Invert preview colors\n"
           << "  --web                          Enable the local WebRTC page (starting at port 8080)\n"
           << "\n"
           << "Resolution requests are checked against the selected camera's capabilities.\n"
           << "Input indexes are 1-based; without --input set, the first source is used.\n"
           << "With no resolution request, the preview prefers 960x540, then 640x480, when supported; otherwise it uses the camera's default mode.\n"
           << "Transform options apply to the live preview and can be combined with input and resolution selection.\n"
           << "In a terminal preview, use + / - to zoom around the center, h / v to flip, i to invert, q to quit, or ? for controls.\n"
           << "Press Ctrl+C to stop the preview.\n";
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

std::string list_camera_resolutions(
    const wcam_app::CameraSourceInfo& source)
{
    std::string output =
        "Supported camera resolutions for " + source.display_name + ":";
    if (source.supported_resolutions.empty()) {
        return output
            + "\nNo discrete capture resolutions were advertised.";
    }

    for (const wcam_app::CameraResolution resolution
         : source.supported_resolutions) {
        output += "\n  " + std::to_string(resolution.width) + "x"
            + std::to_string(resolution.height);
    }
    return output;
}

int start_preview(
    std::size_t selected_index,
    const std::optional<wcam_app::CameraResolution>& requested_resolution,
    const wcam_app::PreviewTransforms& transforms,
    bool web_stream_enabled)
{
    wcam_app::CameraSourceInfo source_info;
    const std::vector<wcam_app::CameraResolution> preferred_resolutions{
        {960, 540},
        {640, 480}
    };
    std::optional<wcam_app::CameraResolution> effective_resolution;
    wcam_app::CameraSourceCaps resolution_caps;
    std::string error;
    wcam_app::CameraSourceElement source =
        wcam_app::create_camera_source_element(
            selected_index,
            requested_resolution,
            preferred_resolutions,
            source_info,
            effective_resolution,
            resolution_caps,
            error);
    if (!source) {
        return print_error(error);
    }

    std::cout << "Starting live preview from "
              << describe_camera_source(source_info);
    if (effective_resolution.has_value()) {
        std::cout << " at " << effective_resolution->width << "x"
                  << effective_resolution->height;
    } else {
        std::cout << " using the camera's default capture mode";
    }
    if (transforms.invert || transforms.flip_horizontally
        || transforms.flip_vertically) {
        std::cout << " with";
        if (transforms.invert) {
            std::cout << " color inversion";
        }
        if (transforms.flip_horizontally) {
            std::cout << (transforms.invert ? "," : "")
                      << " horizontal flip";
        }
        if (transforms.flip_vertically) {
            std::cout << ((transforms.invert || transforms.flip_horizontally)
                    ? ","
                    : "")
                      << " vertical flip";
        }
    }
    std::cout << ". Press Ctrl+C to stop.\n" << std::flush;
    if (!wcam_app::run_video_preview(
            std::move(source),
            std::move(resolution_caps),
            transforms,
            web_stream_enabled,
            error)) {
        return print_error(error);
    }
    return 0;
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
        return start_preview(0, std::nullopt, {}, false);
    }

    std::vector<std::string> actions;
    std::optional<std::size_t> preview_index;
    std::optional<wcam_app::CameraResolution> requested_resolution;
    wcam_app::PreviewTransforms transforms;
    bool web_stream_enabled = false;
    for (int i = 1; i < argc; ++i) {
        const std::string argument(argv[i]);

        if (argument == "--flip-vertically") {
            transforms.flip_vertically = true;
        } else if (argument == "--flip-horizontally") {
            transforms.flip_horizontally = true;
        } else if (argument == "--invert") {
            transforms.invert = true;
        } else if (argument == "--web") {
            web_stream_enabled = true;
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

            if (operation == "get") {
                std::vector<wcam_app::CameraSourceInfo> sources;
                if (!discover_camera_sources(sources)) {
                    return 2;
                }
                actions.push_back(list_camera_sources(sources));
            } else {
                if (preview_index.has_value()) {
                    return print_error("Only one '--input set <INDEX>' is allowed.");
                }
                preview_index = selected_index;
            }
        } else if (argument == "--resolution") {
            if (i + 1 >= argc || argv[i + 1][0] == '-') {
                return print_error(
                    "Expected 'get' or 'set <WIDTHxHEIGHT>' after --resolution.");
            }

            const std::string operation(argv[++i]);
            if (operation == "get") {
                std::vector<wcam_app::CameraSourceInfo> sources;
                if (!discover_camera_sources(sources)) {
                    return 2;
                }
                if (sources.empty()) {
                    return print_error(
                        "No camera input sources were found; cannot query "
                        "supported resolutions.");
                }
                actions.emplace_back(
                    list_camera_resolutions(sources.front()));
            } else if (operation == "set") {
                if (i + 1 >= argc || argv[i + 1][0] == '-') {
                    return print_error(
                        "Expected a resolution after '--resolution set'.");
                }

                const std::string resolution(argv[++i]);
                if (requested_resolution.has_value()) {
                    return print_error(
                        "Only one '--resolution set <WIDTHxHEIGHT>' is allowed.");
                }
                requested_resolution = parse_resolution(resolution);
                if (!requested_resolution.has_value()) {
                    return print_error(
                        "Invalid resolution '" + normalize_resolution(resolution)
                        + "'. Use positive WIDTHxHEIGHT dimensions, such as 640x480.");
                }
            } else {
                return print_error(
                    "Unknown resolution action '" + operation
                    + "'. Use 'get' or 'set <WIDTHxHEIGHT>'.");
            }
        } else {
            return print_error("Unknown option '" + argument + "'.");
        }
    }

    const bool transformations_requested = transforms.flip_vertically
        || transforms.flip_horizontally || transforms.invert;
    if (preview_index.has_value()
        || requested_resolution.has_value()
        || transformations_requested
        || web_stream_enabled) {
        if (!actions.empty()) {
            return print_error(
                "Camera queries cannot be combined with options that start "
                "a live preview.");
        }
        return start_preview(
            preview_index.value_or(0),
            requested_resolution,
            transforms,
            web_stream_enabled);
    }

    for (const std::string& action : actions) {
        std::cout << action << '\n';
    }
    return 0;
}
