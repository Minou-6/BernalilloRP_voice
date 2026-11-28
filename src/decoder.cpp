#include "decoder.h"
#include <opus.h>
#include <cstring>

namespace decoder {

Opus::~Opus() {
    Release();
}

bool Opus::Ensure() {
    if (m_decoder) return true;
    int err = 0;
    m_decoder = opus_decoder_create(kSampleRate, 1, &err);
    if (err != OPUS_OK) m_decoder = nullptr;
    return m_decoder != nullptr;
}

void Opus::Reset() {
    if (m_decoder) opus_decoder_ctl(m_decoder, OPUS_RESET_STATE);
}

void Opus::Release() {
    if (m_decoder) opus_decoder_destroy(m_decoder);
    m_decoder = nullptr;
}

// Bernalillo RP (28/11/2026) : Garry's Mod envoie par defaut des paquets Steam Voice (sv_use_steam_voice 1) :
//   [SteamID 8 octets] puis des operations [code 1 octet] ... puis [CRC 4 octets] ;
//   code 11 = frequence (2 octets), 0 = silence (2 octets : nombre d'echantillons),
//   6 = Opus (2 octets de longueur, puis les trames "longueur, sequence, donnees" deja lues par DecodeFrames).
// Sans sv_use_steam_voice 0 le module d'origine ne decodait rien (et avec 0, GMod x64 passe au codec speex).
// Meme format que SteamVoice::DecompressIntoBuffer de gm_8bit. Le format brut d'origine reste accepte.
void Opus::DecodeFrames(const uint8_t* data, size_t size, std::vector<int16_t>& out) {
    int16_t frame[kMaxFrameSamples];
    size_t pos = 0;
    while (pos + 2 <= size) {
        uint16_t length, sequence;
        std::memcpy(&length, data + pos, 2);
        if (length == 0xFFFF) {
            Reset();
            pos += 2;
            continue;
        }
        if (pos + 4 > size) break;
        std::memcpy(&sequence, data + pos + 2, 2);
        (void)sequence;
        pos += 4;
        if (length == 0) {
            out.insert(out.end(), kFrameSamples, 0);
            continue;
        }
        if (pos + length > size) break;
        int n = opus_decode(m_decoder, data + pos, length, frame, kMaxFrameSamples, 0);
        pos += length;
        if (n <= 0) continue;
        out.insert(out.end(), frame, frame + n);
    }
}

bool Opus::Decode(const uint8_t* data, size_t size, std::vector<int16_t>& out) {
    out.clear();
    if (!data || !Ensure()) return false;

    // paquet Steam Voice ?
    if (size >= 8 + 3 + 4 && (data[8] == 11 || data[8] == 6 || data[8] == 0)) {
        size_t pos = 8;
        size_t end = size - 4;
        bool ok = true;
        while (pos < end) {
            uint8_t op = data[pos++];
            if (op == 11 || op == 0) {
                if (pos + 2 > end) { ok = false; break; }
                if (op == 0) {
                    uint16_t silent;
                    std::memcpy(&silent, data + pos, 2);
                    out.insert(out.end(), silent > kSampleRate ? kSampleRate : silent, 0);
                }
                pos += 2;
            } else if (op == 6) {
                if (pos + 2 > end) { ok = false; break; }
                uint16_t length;
                std::memcpy(&length, data + pos, 2);
                pos += 2;
                if (pos + length > end) { ok = false; break; }
                DecodeFrames(data + pos, length, out);
                pos += length;
            } else {
                ok = false;
                break;
            }
        }
        if (ok) return !out.empty();
        out.clear();
    }

    // format brut d'origine (codec Opus du moteur)
    DecodeFrames(data, size, out);
    return !out.empty();
}

}
