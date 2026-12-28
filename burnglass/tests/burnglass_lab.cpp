// Headless lab for Burnglass: real audio, a real editor, real clicks, and pictures to look at.
#include "GlassLab.h"
#include "Plugin.h"

using namespace lab;

int main(int argc, char** argv) {
    return run(argc, argv, [] {
        burnglass::Plugin plugin;
        generic(plugin);
    });
}
