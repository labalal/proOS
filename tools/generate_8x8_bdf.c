#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum
{
    GLYPH_COUNT = 96,
    ROWS_PER_GLYPH = 8,
    FONT_BYTES = GLYPH_COUNT * ROWS_PER_GLYPH
};

static unsigned char reverse_bits(unsigned char value)
{
    unsigned char reversed = 0;
    for (unsigned bit = 0; bit < 8; ++bit)
    {
        reversed = (unsigned char)((reversed << 1) | (value & 1u));
        value >>= 1;
    }
    return reversed;
}

static void glyph_name(unsigned code, char *buffer, size_t size)
{
    if (code == 32)
        snprintf(buffer, size, "space");
    else if (code < 127)
        snprintf(buffer, size, "U+%04X", code);
    else if (code == 127)
        snprintf(buffer, size, "DEL");
    else
        snprintf(buffer, size, "GLYPH%u", code);
}

int main(int argc, char **argv)
{
    const char *input_path = argc > 1 ? argv[1] : "kernel/fb_font.h";
    const char *output_path = argc > 2 ? argv[2] : "assets/font.bdf";
    FILE *input = fopen(input_path, "r");
    if (!input)
    {
        perror(input_path);
        return 1;
    }

    unsigned char rows[FONT_BYTES];
    size_t row_count = 0;
    int collecting = 0;
    char line[4096];
    while (fgets(line, sizeof(line), input))
    {
        if (!collecting)
        {
            if (strstr(line, "font8x8_basic"))
                collecting = 1;
            continue;
        }
        if (strstr(line, "};"))
            break;

        char *cursor = line;
        char *literal;
        while ((literal = strstr(cursor, "0x")) != NULL)
        {
            char *end = NULL;
            unsigned long value = strtoul(literal, &end, 16);
            if (end == literal + 2 || value > 0xFF || row_count == FONT_BYTES)
            {
                fprintf(stderr, "%s: invalid font data\n", input_path);
                fclose(input);
                return 1;
            }
            rows[row_count++] = reverse_bits((unsigned char)value);
            cursor = end;
        }
    }
    fclose(input);

    if (!collecting || row_count != FONT_BYTES)
    {
        fprintf(stderr, "%s: expected %d font bytes, found %zu\n", input_path, FONT_BYTES,
                row_count);
        return 1;
    }

    FILE *output = fopen(output_path, "w");
    if (!output)
    {
        perror(output_path);
        return 1;
    }

    fputs("STARTFONT 2.1\n"
          "FONT -proOS-proFont-Medium-R-Normal--8-80-75-75-C-80-ISO10646-1\n"
          "SIZE 8 75 75\n"
          "FONTBOUNDINGBOX 8 8 0 0\n"
          "STARTPROPERTIES 6\n"
          "FAMILY_NAME \"proFont\"\n"
          "FOUNDRY \"proOS\"\n"
          "PIXEL_SIZE 8\n"
          "FONT_ASCENT 8\n"
          "FONT_DESCENT 0\n"
          "SPACING \"C\"\n"
          "ENDPROPERTIES\n"
          "CHARS 96\n",
          output);

    for (unsigned index = 0; index < GLYPH_COUNT; ++index)
    {
        unsigned code = index + 32;
        char name[16];
        glyph_name(code, name, sizeof(name));
        fprintf(output,
                "STARTCHAR %s\n"
                "    ENCODING %u\n"
                "    SWIDTH 800 0\n"
                "    DWIDTH 8 0\n"
                "    BBX 8 8 0 0\n"
                "    BITMAP\n",
                name, code);
        for (unsigned row = 0; row < ROWS_PER_GLYPH; ++row)
            fprintf(output, row == 0 ? "    %02X\n" : "%02X\n", rows[index * ROWS_PER_GLYPH + row]);
        fputs("    ENDCHAR\n", output);
    }

    if (fclose(output) != 0)
    {
        perror(output_path);
        return 1;
    }
    printf("Wrote %s\n", output_path);
    return 0;
}
