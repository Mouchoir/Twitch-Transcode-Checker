#include <string>
#include <vector>
#include <sstream>
#include <algorithm>

std::vector<std::string> ParseHlsVariants(const std::string& m3u8Content)
{
    std::vector<std::string> variants;
    std::istringstream stream(m3u8Content);
    std::string line;

    bool nextLineIsVideo = false;
    std::string currentVariantData = "";

    while (std::getline(stream, line)) {
        // Trim whitespace/carriage return
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }

        if (line.rfind("#EXT-X-STREAM-INF:", 0) == 0) {
            // It's a video variant descriptor
            nextLineIsVideo = true;
            currentVariantData = line;
        } else if (line.rfind("#EXT-X-MEDIA:TYPE=AUDIO", 0) == 0) {
            // Audio only track, ignore it
            nextLineIsVideo = false;
        } else if (nextLineIsVideo && !line.empty() && line[0] != '#') {
            // This is the URL line for the video variant
            // streamlink checks 'VIDEO="chunked"' or resolution, but counting STREAM-INF is enough
            variants.push_back(line);
            nextLineIsVideo = false;
        }
    }

    return variants;
}
