// SPDX-License-Identifier: Apache-2.0
//
// The QR code (core/ui/qr_code.h) against those of another encoder for the same texts: Project
// Nayuki's qrcodegen 1.8.0, asked for version 3, error correction M, one segment of bytes and a
// mask of its own choice. Which of the eight masks is the best is left to each encoder's reading
// of the standard, and a reader takes any: these are texts for which both choose the same, and
// each of them another.

#include "ui/qr_code.h"

#include <stddef.h>
#include <string.h>

#include "hac_test.h"

static const struct {
    const char *text;
    uint32_t rows[QR_CODE_MODULES];
} k_codes[] = {
    {"WIFI:T:WPA;S:HomeAir-5CF8;P:48271935;;",
     {0x1fd46e7fu, 0x1057b841u, 0x1751cd5du, 0x1751bb5du, 0x174c6b5du, 0x1053a341u,
      0x1fd5557fu, 0x00145500u, 0x07cf947du, 0x0d4a331du, 0x02e5ee7au, 0x196cb696u,
      0x07975579u, 0x0dba1304u, 0x04f78ddbu, 0x0220c98au, 0x1a898467u, 0x0b787325u,
      0x01d5e445u, 0x11453fa5u, 0x07f7c34du, 0x05120700u, 0x0556867fu, 0x1b1c5941u,
      0x03f7955du, 0x1b08455du, 0x0fe8ed5du, 0x0b54dc41u, 0x030f517fu}},
    {"WIFI:T:WPA;S:HomeAir-0A1B;P:10203040;;",
     {0x1fd4797fu, 0x10526f41u, 0x174d7c5du, 0x1757ad5du, 0x175eb65du, 0x10591241u,
      0x1fd5557fu, 0x00070100u, 0x1a4432edu, 0x0d4c3dbdu, 0x0f50294cu, 0x020109a5u,
      0x0797cc4fu, 0x000cc4b9u, 0x1f9a3953u, 0x02205db2u, 0x173f5670u, 0x1015cd88u,
      0x01d4ff55u, 0x1cf27dacu, 0x1dfa65eeu, 0x05120300u, 0x0950497fu, 0x0111e941u,
      0x03f7845du, 0x16beb35du, 0x1481655du, 0x0b508041u, 0x0eb90d7fu}},
    {"A", {0x1fceed7fu, 0x1054ff41u, 0x17507b5du, 0x174cc45du, 0x1750a35du, 0x10507241u,
           0x1fd5557fu, 0x001e4e00u, 0x1d29edf9u, 0x1ac44683u, 0x08be5bfcu, 0x1e7ad3b7u,
           0x1f6677efu, 0x073a0ab7u, 0x019ad9e5u, 0x05177f90u, 0x17d28df5u, 0x165614b5u,
           0x1af767e7u, 0x08a1aeabu, 0x1bf43ffbu, 0x151b3100u, 0x0751bf7fu, 0x19153941u,
           0x1dfbad5du, 0x0195535du, 0x1f4d6a5du, 0x13b0a041u, 0x05ef4b7fu}},
    {"xyz0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabc",
     {0x1fc6227fu, 0x1059b941u, 0x1754d65du, 0x1747f45du, 0x17463f5du, 0x1048ac41u,
      0x1fd5557fu, 0x000f6400u, 0x09181255u, 0x12d9da1fu, 0x15007359u, 0x1b93b790u,
      0x02f02a7bu, 0x12b9bc3fu, 0x1ed146c6u, 0x0217e9a7u, 0x02f03decu, 0x12b9a292u,
      0x18427355u, 0x0a7a39beu, 0x03f03fc5u, 0x1319af00u, 0x1b537a7fu, 0x1b166c41u,
      0x03f0555du, 0x190fa65du, 0x155c595du, 0x0a2ae641u, 0x1bb8217fu}},
    {"mnopqrstuvwxyz0123456789ABCDEFGHIJKLMNOPQR",
     {0x1fd0d77fu, 0x10505e41u, 0x1746bb5du, 0x1752de5du, 0x1750c45du, 0x10416941u,
      0x1fd5557fu, 0x001c8a00u, 0x148b3cc5u, 0x18e93aafu, 0x17af865bu, 0x1b34d43bu,
      0x004b2549u, 0x10e958a8u, 0x143cf479u, 0x12d00015u, 0x006b2670u, 0x10e9498eu,
      0x12ede95fu, 0x0a8c5f9cu, 0x01fb2973u, 0x11195700u, 0x1152c97fu, 0x13119241u,
      0x09fbee5du, 0x1391185du, 0x1f1ba95du, 0x029dac41u, 0x115bcd7fu}},
};

static void it_is_another_encoders_code_module_for_module(void)
{
    for (size_t i = 0u; i < sizeof(k_codes) / sizeof(k_codes[0]); ++i) {
        qr_code_t qr;
        HAC_CHECK(qr_code_make(&qr, k_codes[i].text));
        for (int32_t y = 0; y < QR_CODE_MODULES; ++y) {
            HAC_CHECK_EQ_U64(qr.rows[y], k_codes[i].rows[y]);
            for (int32_t x = 0; x < QR_CODE_MODULES; ++x) {
                HAC_CHECK(qr_code_dark(&qr, x, y) == ((k_codes[i].rows[y] >> x & 1u) != 0u));
            }
        }
    }
}

static void a_text_too_long_for_it_is_refused(void)
{
    char text[QR_CODE_TEXT_MAX + 2u];
    memset(text, 'a', sizeof(text));
    text[QR_CODE_TEXT_MAX + 1u] = '\0';
    qr_code_t qr;
    memset(&qr, 0xA5, sizeof(qr));
    HAC_CHECK(!qr_code_make(&qr, text));
    for (int32_t y = 0; y < QR_CODE_MODULES; ++y) {
        HAC_CHECK_EQ_U64(qr.rows[y], 0u);
    }
    text[QR_CODE_TEXT_MAX] = '\0';
    HAC_CHECK(qr_code_make(&qr, text));
}

int main(void)
{
    HAC_RUN(it_is_another_encoders_code_module_for_module);
    HAC_RUN(a_text_too_long_for_it_is_refused);
    return hac_test_summary();
}
