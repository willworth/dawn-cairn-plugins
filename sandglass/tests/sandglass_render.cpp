#include "Sandglass.h"
#include "Check.h"

using namespace check;
using FX = sandglass::Sandglass;

int main(int argc, char** argv) {
    if (!options(argc, argv)) return 2;
    FX fx;
    fx.prepare(sr);
    fx.update(FX::presets[0].values);
    test(fx.process({.25f, -.25f}).peak() == .25f, "Placeholder passes sound through");
    return result();
}
