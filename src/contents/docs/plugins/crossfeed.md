# Crossfeed

Easy Effects uses the Crossfeed by bs2b. This plugin is used to improve headphone listening of stereo audio records. It does so by mixing the left and right channel in a way that simulates a stereo speaker setup while using headphones.

**Cutoff**  
Low-Pass filter cutoff frequency.

**Feed**  
Amount of signal from a channel that is sent to the other.

**Delay**  
Extra delay, in microseconds, applied to the signal sent to the opposite channel. Sound from a speaker on the left reaches the right ear slightly later than the left ear, and this delay simulates that interaural time difference. Realistic total delay values are around 390 µs. Mind that the low-pass filter already delays the lowest frequencies by about 260 μs at a 700 Hz cutoff, with lower delays at higher cutoff frequencies; this control only affects the delay on top of that.

**Presets**  
- **Default** - Closest to virtual speaker placement (30°, 3 meters).
- **Cmoy** - Close to Chu Moy's Crossfeed (popular).
- **Jmeier** - Close to Jan Meier's CORDA amplifiers (little change).

## References

- [Wikipedia Crossfeed](https://en.wikipedia.org/wiki/Crossfeed)
- [Bauer Stereophonic-to-Binaural DSP.](http://bs2b.sourceforge.net/)
