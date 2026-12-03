#include "string.h"
#include <stdio.h>
#include "../../Include/raylib.h"

int main(int argc, char **argv) {

    /*std::string _filename;
    std::cout << "Place the image file into this directory and enter the name -> myimage.png" << std::endl;
    std::cin >> _filename;*/

    /*std::cout << argv[0] << std::endl;
    std::cout << argv[1] << std::endl;*/

    char _export_filename[512]; //increase if needed
    strcpy(_export_filename, argv[1]);

    if (IsFileExtension(_export_filename, ".png") || IsFileExtension(_export_filename, ".bmp") ||
        IsFileExtension(_export_filename, ".tga") || IsFileExtension(_export_filename, ".jpg") ||
        IsFileExtension(_export_filename, ".gif") || IsFileExtension(_export_filename, ".pic") ||
        IsFileExtension(_export_filename, ".psd"))
    {
        Image _image = LoadImage(_export_filename);
        ExportImageAsCode(_image, TextFormat("%s.h", argv[1]));
        UnloadImage(_image);
    } else {
        printf("Wrong image format!\n");
    }

    return 0;
}