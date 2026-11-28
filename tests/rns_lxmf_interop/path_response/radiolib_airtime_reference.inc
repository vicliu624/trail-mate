// RadioLib 7.4.0, SX126x::calculateTimeOnAir LoRa branch.
// Original SX126x.cpp SHA256:
// 1133be40ba8523f861965299d039fa057122f97f3fb564c61a405eb5505aacf7
// Only the wrapper/types are adapted. See LICENSE.RadioLib for the MIT license.
uint32_t oracle_lora(DataRate dr, PacketConfig pc, size_t len)
{

    uint32_t symbolLength_us = ((uint32_t)(1000 * 10) << dr.lora.spreadingFactor) / (dr.lora.bandwidth * 10);
    uint8_t sfCoeff1_x4 = 17; // (4.25 * 4)
    uint8_t sfCoeff2 = 8;
    if (dr.lora.spreadingFactor == 5 || dr.lora.spreadingFactor == 6)
    {
        sfCoeff1_x4 = 25; // 6.25 * 4
        sfCoeff2 = 0;
    }
    uint8_t sfDivisor = 4 * dr.lora.spreadingFactor;
    if (pc.lora.ldrOptimize)
    {
        sfDivisor = 4 * (dr.lora.spreadingFactor - 2);
    }
    const int8_t bitsPerCrc = 16;
    const int8_t N_symbol_header = pc.lora.implicitHeader ? 0 : 20;

    // numerator of equation in section 6.1.4 of SX1268 datasheet v1.1 (might not actually be bitcount, but it has len * 8)
    int16_t bitCount = (int16_t)8 * len + pc.lora.crcEnabled * bitsPerCrc - 4 * dr.lora.spreadingFactor + sfCoeff2 + N_symbol_header;
    if (bitCount < 0)
    {
        bitCount = 0;
    }
    // add (sfDivisor) - 1 to the numerator to give integer CEIL(...)
    uint16_t nPreCodedSymbols = (bitCount + (sfDivisor - 1)) / (sfDivisor);

    // preamble can be 65k, therefore nSymbol_x4 needs to be 32 bit
    uint32_t nSymbol_x4 = (pc.lora.preambleLength + 8) * 4 + sfCoeff1_x4 + nPreCodedSymbols * dr.lora.codingRate * 4;

    return ((symbolLength_us * nSymbol_x4) / 4);
}
