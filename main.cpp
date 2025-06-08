#include <iostream>

#include "lib/arg_parser.hpp"

int main() {
    parsing::ArgParser parser("optimizations.exe");

    parser.AddStringArgument('i', "input");
    parser.AddStringArgument('o', "output");
    parser.AddStringArgument("coef");
    parser.AddStringArgument("schedule");
    parser.AddStringArgument("chunk_size");

    
}