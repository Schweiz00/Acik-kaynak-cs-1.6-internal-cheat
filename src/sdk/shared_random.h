#pragma once
#include <cstdint>
#include <cstring>

// =========================================================================
//  CS 1.6 PAYLASIMLI RASTGELE SAYI URETECI (UTIL_SharedRandomFloat)
//
//  Weapon spread'i bu uretec belirler. mp.dll sub_100C2E80'in disassembly'si
//  ile BIRE BIR dogrulandi (md5 cda621ac04caef6eb083c0f1e828049a):
//
//    U_Srand:  idx = (seed + raw(low) + raw(high)) & 0xFF; glSeed = T[idx]
//    U_Random: t = 69069*glSeed; glSeed = t + T[t & 0xFF] + 1
//    sonuc:    U_Srand -> U_Random x2 -> r = U_Random() & 0xFFFF
//              return low + (r/65536.0) * (int)(high-low)
//
//  (Disassembly'de 69069 carpimi LEA zinciriyle yapiliyor ve tablo indeksi
//   "-51*glSeed" olarak gorunuyor; 69069 mod 256 == 205 == -51 oldugu icin
//   bu tam olarak (69069*glSeed) & 0xFF demektir.)
//
//  FireBullets3 saçılmayi soyle hesaplar (seed = usercmd random_seed):
//    x = SRF(seed)   + SRF(seed+1)
//    y = SRF(seed+2) + SRF(seed+3)
//  low=-0.5, high=0.5 icin ham bit toplami 0xFE000000 -> alt byte 0, yani
//  SONUC YALNIZCA (seed & 0xFF)'E BAGLI: toplam 256 olasilik.
//
//  256 olasiligin tamami denendi; en dar saçılma:
//    seed & 0xFF == 9  ->  x = -0.00618, y = -0.03058
//  (rastgele seed'de |x|,|y| ~0.5 mertebesinde; yani ~16-30x daha dar.)
// =========================================================================
namespace sdk::shared_random {

inline constexpr uint32_t BEST_SEED_LOW_BYTE = 9;

inline constexpr uint32_t TABLE[256] = {
    0x00007139u, 0x00006A02u, 0x00006759u, 0x000024EBu, 0x00004564u, 0x00002A9Du, 0x00007076u, 0x0000220Cu,
    0x000018D9u, 0x000012F5u, 0x00004586u, 0x000055D9u, 0x00004CBBu, 0x000050B6u, 0x00002A52u, 0x00004E87u,
    0x000069BBu, 0x00006FDAu, 0x000048BFu, 0x000064F9u, 0x00002180u, 0x0000667Au, 0x00005D4Fu, 0x00004734u,
    0x00007F4Bu, 0x000012E4u, 0x00000CEAu, 0x00000713u, 0x00000BDBu, 0x00005FEFu, 0x000047DFu, 0x0000013Bu,
    0x0000688Eu, 0x0000038Bu, 0x00005E26u, 0x00003052u, 0x000025CAu, 0x00000B9Cu, 0x000028E8u, 0x0000406Cu,
    0x0000589Bu, 0x00002D09u, 0x00006D40u, 0x000076C6u, 0x0000339Du, 0x0000090Fu, 0x00005C44u, 0x000041B7u,
    0x0000271Du, 0x00005CDCu, 0x0000543Fu, 0x000004E3u, 0x00004C7Bu, 0x00004F59u, 0x00004741u, 0x000075B2u,
    0x000020D2u, 0x00005147u, 0x00006ADAu, 0x00001C01u, 0x000052DBu, 0x0000438Du, 0x00001522u, 0x00004B17u,
    0x0000280Fu, 0x000057D0u, 0x00006AFCu, 0x000026DAu, 0x00003D0Cu, 0x00005F45u, 0x0000439Cu, 0x00000942u,
    0x0000253Au, 0x00007BC3u, 0x00006547u, 0x00005C0Fu, 0x00002DAEu, 0x0000671Du, 0x00007F5Au, 0x00003AB7u,
    0x0000474Fu, 0x000044AEu, 0x0000058Eu, 0x000070A3u, 0x00005C37u, 0x00003135u, 0x0000507Au, 0x0000279Au,
    0x0000145Cu, 0x000004E4u, 0x0000275Au, 0x00005A7Eu, 0x00004D6Fu, 0x00007BB3u, 0x0000170Eu, 0x00006036u,
    0x00004A04u, 0x000037FAu, 0x00003A66u, 0x000022EBu, 0x00005BF4u, 0x0000533Fu, 0x0000579Cu, 0x00005777u,
    0x00000DFFu, 0x0000714Cu, 0x00007722u, 0x0000491Au, 0x000010B6u, 0x00000985u, 0x0000579Eu, 0x00000D6Fu,
    0x00006E99u, 0x00005A79u, 0x00006334u, 0x0000349Fu, 0x00004B7Cu, 0x00003BB7u, 0x00000A03u, 0x000049D5u,
    0x0000332Fu, 0x000041E3u, 0x000025F2u, 0x000037F2u, 0x00003B5Du, 0x00006909u, 0x00004BACu, 0x00006681u,
    0x00007CB5u, 0x00003930u, 0x00002CE9u, 0x000022EDu, 0x00002748u, 0x00001933u, 0x00006FF0u, 0x000029F1u,
    0x00003632u, 0x000043CCu, 0x00002059u, 0x00006551u, 0x0000067Du, 0x000012F2u, 0x00001D18u, 0x000031C8u,
    0x00005542u, 0x00001565u, 0x000027B7u, 0x00004141u, 0x00006911u, 0x00002287u, 0x000078E3u, 0x00006D4Au,
    0x00006A93u, 0x0000606Du, 0x00007E2Au, 0x00000DC5u, 0x0000306Eu, 0x00007036u, 0x00002503u, 0x000027E0u,
    0x00000269u, 0x0000349Bu, 0x0000570Fu, 0x00000948u, 0x000017D1u, 0x000066C8u, 0x00000B9Eu, 0x0000239Au,
    0x0000551Bu, 0x00006D6Au, 0x00001275u, 0x00003C1Bu, 0x00000CCAu, 0x00002A0Au, 0x00007BCFu, 0x000043A8u,
    0x00004794u, 0x00003099u, 0x000041A1u, 0x00006AF0u, 0x000057C0u, 0x00001D4Cu, 0x00001622u, 0x000046E0u,
    0x00003BD2u, 0x00007CAAu, 0x00007B8Bu, 0x0000195Fu, 0x0000146Au, 0x000079E3u, 0x0000091Bu, 0x0000123Cu,
    0x0000316Au, 0x00004763u, 0x0000015Fu, 0x00001C64u, 0x00007A57u, 0x000075A7u, 0x00001DB0u, 0x00000B59u,
    0x00003602u, 0x00002C4Fu, 0x000032FDu, 0x00003CDFu, 0x00007567u, 0x00007975u, 0x000013CBu, 0x000002F9u,
    0x000025D5u, 0x00002B3Eu, 0x00005379u, 0x00006A13u, 0x00000E4Fu, 0x000067AEu, 0x00004EC9u, 0x00002F81u,
    0x00003C33u, 0x000076C1u, 0x00001D9Cu, 0x00007C28u, 0x00002319u, 0x000072B7u, 0x000051FDu, 0x0000377Bu,
    0x000073FEu, 0x000052AFu, 0x00002861u, 0x000006AAu, 0x00006FA2u, 0x00000377u, 0x00000D2Du, 0x00004C15u,
    0x0000382Eu, 0x000002A3u, 0x00001B79u, 0x00003B07u, 0x0000661Au, 0x00002FDCu, 0x00007914u, 0x000053A1u,
    0x0000644Eu, 0x0000487Bu, 0x000033C8u, 0x00005B14u, 0x00005787u, 0x00004157u, 0x000003DFu, 0x00002414u,
    0x000014FDu, 0x000072DAu, 0x000017E5u, 0x00003B89u, 0x00006C43u, 0x00004B5Bu, 0x00004DB0u, 0x00004D87u,
};

inline uint32_t u_random(uint32_t& gl_seed) {
    const uint32_t t = 69069u * gl_seed;
    gl_seed = t + TABLE[t & 0xFFu] + 1u;
    return gl_seed;
}

// UTIL_SharedRandomFloat birebir karsiligi.
inline float shared_random_float(uint32_t seed, float low, float high) {
    uint32_t lo_bits, hi_bits;
    std::memcpy(&lo_bits, &low,  4);
    std::memcpy(&hi_bits, &high, 4);

    uint32_t gl = TABLE[(seed + lo_bits + hi_bits) & 0xFFu];
    u_random(gl);
    u_random(gl);

    const int range = static_cast<int>(high - low);
    if (range == 0) return low;

    const uint32_t r = u_random(gl) & 0xFFFFu;
    return low + static_cast<float>(static_cast<double>(r) * (1.0 / 65536.0) * range);
}

// FireBullets3'un sacilma carpanlari (x,y) — verilen seed icin.
inline void spread_for_seed(uint32_t seed, float& x, float& y) {
    x = shared_random_float(seed,     -0.5f, 0.5f)
      + shared_random_float(seed + 1, -0.5f, 0.5f);
    y = shared_random_float(seed + 2, -0.5f, 0.5f)
      + shared_random_float(seed + 3, -0.5f, 0.5f);
}

} // namespace sdk::shared_random
