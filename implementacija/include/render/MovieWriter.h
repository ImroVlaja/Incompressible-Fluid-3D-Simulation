#pragma once
// Snimanje animacije iz fluid_app bez dodatnih biblioteka:
//   GifWriter       animirani GIF (GIF89a, LZW, paleta od 256 boja za svaki frame, median cut), petlja
//   MjpegAviWriter  AVI sa Motion-JPEG frameovima (JPEG pravi VTK); otvara se u VLC-u, Windows playeru, PowerPointu
// Slike su RGB, 8 bita po kanalu, redovi odozgo nadolje.

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

class GifWriter {
public:
    ~GifWriter();
    // delay izmedju frameova = 100 / fps stotinki (GIF nema finiju rezoluciju).
    bool open(const std::string& path, int width, int height, double fps);
    bool addFrame(const std::uint8_t* rgb);
    bool close();
    int  frames() const { return frames_; }

private:
    std::FILE* f_ = nullptr;
    int        w_ = 0, h_ = 0, delay_ = 4, frames_ = 0;
    std::vector<std::uint8_t> idx_;
};

class MjpegAviWriter {
public:
    ~MjpegAviWriter();
    bool open(const std::string& path, int width, int height, double fps);
    bool addJpeg(const std::uint8_t* data, std::size_t size);
    bool close();
    int  frames() const { return static_cast<int>(sizes_.size()); }

private:
    std::FILE*                 f_ = nullptr;
    int                        w_ = 0, h_ = 0;
    double                     fps_ = 30.0;
    long                       moviStart_ = 0;   // polozaj oznake "movi" (od nje se racunaju pomaci u idx1)
    std::vector<std::uint32_t> offsets_, sizes_;
    std::uint32_t              maxSize_ = 0;
};

// Smanjenje slike (prosjek bloka) za manji GIF; scale u (0, 1].
void downscaleRgb(const std::vector<std::uint8_t>& in, int w, int h, double scale, std::vector<std::uint8_t>& out,
                  int& ow, int& oh);

// Putanja do ffmpeg-a na PATH-u (prazno ako ga nema); za .mp4 se AVI pretvara njime.
std::string findFfmpeg();
