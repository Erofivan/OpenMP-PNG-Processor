// Copyright 2025 Erofivan
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//      http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#include <omp.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include <algorithm> // For std::min/max

#include "lib/arg_parser.hpp"

// Represents an image with its properties and pixel data.
struct Image {
    size_t width = 0;   // Image width in pixels.
    size_t height = 0;  // Image height in pixels.
    size_t channels = 0;  // Number of color channels: 1 for P5 (grayscale), 3 for P6 (RGB).
    std::vector<unsigned char> data;  // Raw pixel data, stored row by row.
};

// Reads an image from a file in PNM format (P5 or P6).
// @param path The path to the input image file.
// @param img A reference to an Image struct where the data will be loaded.
static void ReadPnm(const std::string& path, Image& img) {
    // Open the file in binary mode to correctly read pixel data.
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("Cannot open input file: " + path);
    }

    // Read the "magic number" to identify the PNM format.
    std::string magic_number;
    in >> magic_number;
    if (magic_number == "P5") {
        img.channels = 1;  // P5 is for grayscale images.
    } else if (magic_number == "P6") {
        img.channels = 3;  // P6 is for color (RGB) images.
    } else {
        throw std::runtime_error("Unsupported PNM format (must be P5 or P6)");
    }

    // Read image dimensions and the maximum color value.
    in >> img.width >> img.height;
    int max_val = 0;
    in >> max_val;
    if (max_val != 255) {
        throw std::runtime_error("Only 8-bit depth (max value 255) is supported");
    }

    // The PNM header is followed by a single whitespace character that must be consumed.
    in.get();

    if (img.width <= 0 || img.height <= 0) {
        throw std::runtime_error("Invalid image dimensions");
    }

    // Calculate the total size of the pixel data and read it into the vector.
    size_t data_size = static_cast<size_t>(img.width) * img.height * img.channels;
    img.data.resize(data_size);
    in.read(reinterpret_cast<char*>(img.data.data()), static_cast<long long>(data_size));

    // Verify that the expected amount of data was read.
    if (static_cast<size_t>(in.gcount()) != data_size) {
        throw std::runtime_error("Unexpected EOF while reading image data");
    }
}

// Writes an image to a file in PNM format.
// @param path The path to the output image file.
// @param img A reference to the Image struct containing the data to write.
static void WritePnm(const std::string& path, const Image& img) {
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        throw std::runtime_error("Cannot open output file: " + path);
    }

    // Write the appropriate PNM header based on the number of channels.
    out << (img.channels == 1 ? "P5\n" : "P6\n");
    out << img.width << " " << img.height << "\n255\n";

    // Write the raw pixel data.
    out.write(reinterpret_cast<const char*>(img.data.data()), static_cast<long long>(img.data.size()));
    if (!out) {
        throw std::runtime_error("Failed to write image data");
    }
}

// Computes histograms for the image channels in parallel.
// To avoid race conditions, each thread calculates a private, local histogram.
// After the loop, these local histograms are safely merged into the global
// histograms inside a critical section.
// @param img The input image.
// @param hist_r The global histogram for the red channel (or grayscale).
// @param hist_g The global histogram for the green channel.
// @param hist_b The global histogram for the blue channel.
static void ComputeHistograms(const Image& img,
                                  std::vector<uint64_t>& hist_r,
                                  std::vector<uint64_t>& hist_g,
                                  std::vector<uint64_t>& hist_b) {
    const size_t num_pixels = static_cast<size_t>(img.width) * img.height;

    if (img.channels == 1) {  // Grayscale image
        hist_r.assign(256, 0);
        // OpenMP directive to create a parallel region.
        // The code within this {...} block will be executed by multiple threads simultaneously.
        #pragma omp parallel
        {
            // Each thread has its own (private) histogram.
            // This is done to avoid a race condition,
            // where multiple threads try to modify the same data simultaneously.
            std::vector<uint64_t> local_hist(256, 0);

            // OpenMP directive to distribute loop iterations among threads.
            // schedule(runtime) means that the distribution strategy (static/dynamic)
            // is determined at runtime, providing flexibility.
            // nowait removes the implicit barrier at the end of the loop. Threads that have finished
            // their part of the work can immediately proceed to the critical section.
            #pragma omp for schedule(runtime) nowait
            for (size_t i = 0; i < num_pixels; ++i) {
                local_hist[img.data[i]]++;
            }
            // OpenMP directive defining a critical section.
            // Only one thread can execute the code inside this block at any given time.
            // This is necessary to safely merge the local histograms into the global one,
            // preventing data corruption from simultaneous writes.
            #pragma omp critical
            {
                for (int i = 0; i < 256; ++i) {
                    hist_r[i] += local_hist[i];
                }
            }
        }
    } else {  // RGB image
        hist_r.assign(256, 0);
        hist_g.assign(256, 0);
        hist_b.assign(256, 0);
        // Create a parallel region for multithreaded processing.
        #pragma omp parallel
        {
            // Each thread has its own private histograms for each color channel,
            // to avoid a race condition during counting.
            std::vector<uint64_t> local_r(256, 0), local_g(256, 0), local_b(256, 0);
            
            // Distribute the pixel processing loop iterations among threads.
            // schedule(runtime) allows configuring the schedule at runtime.
            // nowait allows threads not to wait for each other after the loop, speeding up
            // the transition to the results merging stage.
            #pragma omp for schedule(runtime) nowait
            for (size_t i = 0; i < num_pixels; ++i) {
                local_r[img.data[i * 3 + 0]]++;
                local_g[img.data[i * 3 + 1]]++;
                local_b[img.data[i * 3 + 2]]++;
            }
            
            // A critical section for the safe merging of local results
            // into the global histograms. It ensures that only one thread
            // updates the shared data at a time, preventing conflicts.
            #pragma omp critical
            {
                for (int i = 0; i < 256; ++i) {
                    hist_r[i] += local_r[i];
                    hist_g[i] += local_g[i];
                    hist_b[i] += local_b[i];
                }
            }
        }
    }
}

// Finds the lower and upper brightness bounds for a single channel histogram.
// This is used to identify the range of values to stretch.
// @param hist The histogram for a single color channel.
// @param ignore_count The number of darkest and brightest pixels to ignore.
// @param lo A reference to store the calculated lower bound.
// @param hi A reference to store the calculated upper bound.
static void FindChannelBounds(const std::vector<uint64_t>& hist,
                                  uint64_t ignore_count, int& lo, int& hi) {
    // Find the lower bound by iterating from the darkest value (0).
    uint64_t current_sum = 0;
    lo = 0;
    for (int i = 0; i < 256; ++i) {
        current_sum += hist[i];
        if (current_sum > ignore_count) {
            lo = i;
            break;
        }
    }

    // Find the upper bound by iterating from the brightest value (255).
    current_sum = 0;
    hi = 255;
    for (int i = 255; i >= 0; --i) {
        current_sum += hist[i];
        if (current_sum > ignore_count) {
            hi = i;
            break;
        }
    }
}

// Configures the OpenMP runtime schedule based on command-line arguments.
// @param schedule_kind The type of schedule ("static" or "dynamic").
// @param chunk_size The size of chunks for loop iterations.
static void SetOmpSchedule(const std::string& schedule_kind, int chunk_size) {
    if (schedule_kind.empty()) {
        return;  // No schedule specified, use OpenMP defaults.
    }

    omp_sched_t kind;
    if (schedule_kind == "dynamic") {
        kind = omp_sched_dynamic;
    } else if (schedule_kind == "static") {
        kind = omp_sched_static;
    } else {
        throw std::runtime_error("Schedule must be 'static' or 'dynamic'");
    }

    // Set the schedule and chunk size. If chunk_size is 0, OpenMP will use
    // its default chunking behavior for the chosen schedule.
    omp_set_schedule(kind, chunk_size);
}

// Main entry point of the program.
int main(int argc, char** argv) {
    try {
        bool no_omp_present = false;
        std::vector<char*> filtered_argv;
        for (int i = 0; i < argc; ++i) {
            if (std::strcmp(argv[i], "--no-omp") == 0) {
                no_omp_present = true;
            } else {
                filtered_argv.push_back(argv[i]);
            }
        }
        int filtered_argc = static_cast<int>(filtered_argv.size());
        char** filtered_argv_ptr = filtered_argv.data();

        // Setup and parse command-line arguments.
        parsing::ArgParser parser("contrast_enhancer");
        parser.AddStringArgument('i', "input", "path to input PNM file");
        parser.AddStringArgument('o', "output", "path to output PNM file");
        parser.AddStringArgument('c', "coef", "fraction of pixels to ignore [0.0, 0.5)");
        parser.AddStringArgument('s', "schedule", "OpenMP schedule (static/dynamic)");
        parser.AddStringArgument('z', "chunk_size", "OpenMP chunk size (>= 0)");
        
        // Add argument for controlling OpenMP threads.
        // The --no-omp flag is handled manually above to avoid parser issues.
        parser.AddStringArgument('m', "omp-threads", "Number of threads ('default' or a positive integer)");

        if (!parser.Parse(filtered_argc, filtered_argv_ptr)) {
            std::cerr << "Argument parsing failed. Use --help for details.\n";
            return 1;
        }

        auto omp_threads_str = parser.GetStringValue("omp-threads");

        // --- Threading configuration based on flags ---
        if (no_omp_present && !omp_threads_str.empty()) {
            std::cerr << "Error: --no-omp and --omp-threads cannot be used together.\n";
            return 1;
        }

        if (no_omp_present) {
            omp_set_num_threads(1);
        } else if (!omp_threads_str.empty()) {
            if (omp_threads_str == "default") {
                // Default behavior, do nothing special.
            } else {
                try {
                    int num_threads = std::stoi(omp_threads_str);
                    if (num_threads <= 0) {
                        std::cerr << "Error: --omp-threads value must be a positive integer.\n";
                        return 1;
                    }
                    omp_set_num_threads(num_threads);
                } catch (const std::exception& e) {
                    std::cerr << "Error: Invalid value for --omp-threads. Must be 'default' or a positive integer.\n";
                    return 1;
                }
            }
        }
        // If neither flag is present, OpenMP uses its default thread count.
        // --- End of threading configuration ---

        auto input_path = parser.GetStringValue("input");
        auto output_path = parser.GetStringValue("output");
        auto coef_str = parser.GetStringValue("coef");

        if (input_path.empty() || output_path.empty() || coef_str.empty()) {
            std::cerr << "Error: --input, --output, and --coef are required.\n";
            return 1;
        }

        // Validate the coefficient value.
        double coef = std::stod(coef_str);
        if (coef < 0.0 || coef >= 0.5) {
            std::cerr << "Error: --coef must be in the range [0.0, 0.5).\n";
            return 1;
        }

        // Handle schedule settings: prioritize compile-time macros over command-line args.
        #ifdef SCHEDULE_KIND
            // If compiled with macros, use them and ignore command-line arguments for schedule.
            #define QUOTE(name) #name
            #define STR(macro) QUOTE(macro)
            std::string schedule_kind_str = STR(SCHEDULE_KIND);
            int chunk_size_val = SCHEDULE_CHUNK_SIZE;
            SetOmpSchedule(schedule_kind_str, chunk_size_val);
        #else
            // Otherwise, use command-line arguments.
            auto schedule_kind = parser.GetStringValue("schedule");
            auto chunk_size_str = parser.GetStringValue("chunk_size");
            int chunk_size = 0;
            if (!chunk_size_str.empty()) {
                chunk_size = std::stoi(chunk_size_str);
                if (chunk_size < 0) {
                    std::cerr << "Error: --chunk_size must be non-negative.\n";
                    return 1;
                }
            }
            SetOmpSchedule(schedule_kind, chunk_size);
        #endif

        Image img;
        ReadPnm(input_path, img);

        // Start the timer.
        double t0 = omp_get_wtime();

        // Determine the actual number of threads used in the parallel region.
        int threads_used = 1; // Default to 1 for non-OpenMP or single-thread cases
        #pragma omp parallel
        {
            #pragma omp single
            {
                threads_used = omp_get_num_threads();
            }
        }

        const size_t num_pixels = static_cast<size_t>(img.width) * img.height;
        if (num_pixels == 0) {  // Handle empty images.
            WritePnm(output_path, img);
            double t1 = omp_get_wtime();
            std::printf("Time (%i threads): %lg\n", threads_used, (t1 - t0) * 1000.0);
            return 0;
        }

        std::vector<uint64_t> hist_r, hist_g, hist_b;
        ComputeHistograms(img, hist_r, hist_g, hist_b);

        // Calculate the number of pixels to ignore at both ends of the histogram.
        const uint64_t ignore_count = static_cast<uint64_t>(coef * static_cast<double>(num_pixels));

        int min_val = 0, max_val = 255;
        if (img.channels == 1) {
            FindChannelBounds(hist_r, ignore_count, min_val, max_val);
        } else {
            int r_lo, r_hi, g_lo, g_hi, b_lo, b_hi;
            FindChannelBounds(hist_r, ignore_count, r_lo, r_hi);
            FindChannelBounds(hist_g, ignore_count, g_lo, g_hi);
            FindChannelBounds(hist_b, ignore_count, b_lo, b_hi);
            // To preserve the original hues, the stretching must be uniform across all
            // color channels. We use the most extreme bounds found among R, G, and B.
            min_val = std::min({r_lo, g_lo, b_lo});
            max_val = std::max({r_hi, g_hi, b_hi});
        }

        // If the effective range is empty (e.g., a single-color image),
        // there is nothing to do.
        if (min_val >= max_val) {
            WritePnm(output_path, img);
            double t1 = omp_get_wtime();
            std::printf("Time (%i threads): %lg\n", threads_used, (t1 - t0) * 1000.0);
            return 0;
        }

        // Create a Look-Up Table (LUT) to quickly map old pixel values to new ones.
        // This is much faster than performing the calculation for every pixel.
        unsigned char lut[256];
        double scale = 255.0 / (max_val - min_val);
        for (int v = 0; v < 256; ++v) {
            if (v <= min_val) {
                lut[v] = 0;  // Clamp values below the lower bound to 0.
            } else if (v >= max_val) {
                lut[v] = 255;  // Clamp values above the upper bound to 255.
            } else {
                // Linearly stretch the value to the full [0, 255] range.
                // Add 0.5 for proper rounding before casting to unsigned char.
                lut[v] = static_cast<unsigned char>((v - min_val) * scale + 0.5);
            }
        }

        // Apply the LUT to every pixel in the image, in parallel.
        // 'parallel for' is a combined directive that creates a parallel
        // region and immediately distributes the loop iterations. Since the transformation
        // of each pixel is independent, this is an ideal task for parallelization.
        #pragma omp parallel for schedule(runtime)
        for (size_t i = 0; i < img.data.size(); ++i) {
            img.data[i] = lut[img.data[i]];
        }

        WritePnm(output_path, img);

        // Stop the timer and print the elapsed time in milliseconds.
        double t1 = omp_get_wtime();
        std::printf("Time (%i threads): %lg\n", threads_used, (t1 - t0) * 1000.0);

    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }

    return 0;
}
