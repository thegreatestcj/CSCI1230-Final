#include <vk_engine.h>

int main(int argc, char* argv[])
{
    VulkanEngine engine;
    engine.options = AppOptions::parse(argc, argv);

    engine.init();

    engine.run();

    engine.cleanup();

    return 0;
}
