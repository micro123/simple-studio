#include "preview_host.hpp"
#include "../src/widgets.hpp"

int main(int argc, char **argv)
{
    return StudioPreview::run(argc, argv,
                              {.configure = [](StudioPreview::Page page)
                               {
                                   return StudioUi::load_studio_icons(page.app, false);
                               }});
}
