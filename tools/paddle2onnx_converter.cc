/*
 * paddle2onnx_converter.cc
 *
 * Minimal CLI tool to convert PaddlePaddle inference models to ONNX format.
 * Links against Paddle2ONNX v1.2.3 static library — no Python required.
 *
 * Usage:
 *   paddle2onnx_converter <pdmodel> <pdiparams> <output.onnx> [opset_version]
 *
 * Exit codes:
 *   0 — success
 *   1 — usage error / missing arguments
 *   2 — conversion failed
 *   3 — file I/O error
 */

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>

#include "paddle2onnx/converter.h"

static void usage(const char* argv0)
{
    std::cerr << "Usage: " << argv0
              << " <inference.pdmodel> <inference.pdiparams> <output.onnx> [opset_version]\n"
              << "\n"
              << "  Converts a PaddlePaddle inference model to ONNX format.\n"
              << "  Default opset_version is 11 (standard for PaddleOCR models).\n";
}

int main(int argc, char* argv[])
{
    if (argc < 4) {
        usage(argv[0]);
        return 1;
    }

    const char* pdmodel_path  = argv[1];
    const char* pdiparams_path = argv[2];
    const char* output_path    = argv[3];
    int opset_version = 11;

    if (argc >= 5) {
        opset_version = std::atoi(argv[4]);
        if (opset_version < 7 || opset_version > 20) {
            std::cerr << "Error: opset_version must be between 7 and 20, got "
                      << argv[4] << "\n";
            return 1;
        }
    }

    // Verify input files exist
    {
        std::ifstream f1(pdmodel_path, std::ios::binary);
        if (!f1.good()) {
            std::cerr << "Error: cannot open pdmodel file: " << pdmodel_path << "\n";
            return 3;
        }
        std::ifstream f2(pdiparams_path, std::ios::binary);
        if (!f2.good()) {
            std::cerr << "Error: cannot open pdiparams file: " << pdiparams_path << "\n";
            return 3;
        }
    }

    std::cout << "Converting PaddlePaddle model to ONNX ...\n"
              << "  pdmodel:  " << pdmodel_path << "\n"
              << "  pdiparams: " << pdiparams_path << "\n"
              << "  output:    " << output_path << "\n"
              << "  opset:     " << opset_version << "\n";

    char* onnx_data = nullptr;
    int   onnx_size = 0;

    bool ok = paddle2onnx::Export(
        pdmodel_path,
        pdiparams_path,
        &onnx_data,
        &onnx_size,
        static_cast<int32_t>(opset_version),
        true,               // auto_upgrade_opset
        true,               // verbose
        true,               // enable_onnx_checker
        false,              // enable_experimental_op
        true,               // enable_optimize
        nullptr, 0,         // no custom ops
        "onnxruntime"       // deploy_backend
    );

    if (!ok || !onnx_data || onnx_size <= 0) {
        std::cerr << "Error: paddle2onnx::Export() failed.\n";
        return 2;
    }

    // Write ONNX model to disk
    std::ofstream out(output_path, std::ios::binary);
    if (!out.good()) {
        std::cerr << "Error: cannot open output file for writing: "
                  << output_path << "\n";
        delete[] onnx_data;
        return 3;
    }

    out.write(onnx_data, onnx_size);
    out.close();

    delete[] onnx_data;

    std::cout << "Success: wrote " << onnx_size << " bytes to " << output_path << "\n";
    return 0;
}
