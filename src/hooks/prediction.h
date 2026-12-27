#pragma once

namespace hooks::prediction {

bool install();
void remove();

// Yeni komuttan önce: oyunun son komut için yaptığı tahmini kaydeder.
void note();

// Son komutla yere değildi: sunucu da kesin aynı komutta mı değdi?
bool sure_landing();

// Sunucu zıplarken hızı kesmiyorsa oyunun kendi tahmini de kesmesin.
void keep_speed(bool on);

// Bunny kapandı ya da bağlantı değişti: her şey oyunun kendi hâline döner.
void reset();

} // namespace hooks::prediction
