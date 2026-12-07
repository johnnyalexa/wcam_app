#include <gst/gst.h>

#include <iostream>

int main(int argc, char* argv[])
{
    gst_init(&argc, &argv);

    guint major = 0;
    guint minor = 0;
    guint micro = 0;
    guint nano = 0;
    gst_version(&major, &minor, &micro, &nano);

    std::cout << "wcam_app\n";
    std::cout << "GStreamer " << major << '.' << minor << '.' << micro;
    if (nano != 0) {
        std::cout << '.' << nano;
    }
    std::cout << '\n';

    return 0;
}
