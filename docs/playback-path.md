# How audio travels from USB to the KZ T1 headphones

The computer sends audio in chunks, but the drivers need a continuous signal.
The buffer smooths out the gaps between USB packets. The resampler matches the rate
at which samples arrive and are consumed. The DAC turns digital values into
an analog signal, and the output stage feeds it to the drivers.

## The music path in Koza

This is how playback worked in the [one-minute test with the microphone](journal/usb.md#one-minute-full-duplex-at-48-khz).
Solid arrows show the audio path, dashed ones show control.
The return path from the microphone to the computer is omitted here.

```mermaid
flowchart TD
    PC["App and ALSA on the host"] -->|"USB Audio 2.0 · stereo PCM16"| USB
    subgraph FW["Koza · processing on the T1 processor"]
        USB["USB OUT 0x02 · TinyUSB<br/>48 stereo frames every 1 ms"]
        USB --> SRC["Software resampler<br/>Shared step for L and R"]
        SRC --> RAM["Ring buffer in SRAM<br/>4 blocks of 1,920 stereo frames"]
        RAM --> DMA["DMA reads a ready block"]
        DMA -.->|"Read position"| CTRL["Frame margin calculation"]
        RAM -.->|"Write position"| CTRL
        CTRL -.->|"Step correction"| SRC
    end
    subgraph CODEC["T1 audio codec"]
        FIFO["TX FIFO · queue of digital samples"]
        FIFO --> DIG["L and R digital path<br/>Filtering and level control"]
        DIG --> DAC["L and R DAC<br/>Digital values → analog signal"]
        DAC --> AMP["Output stage<br/>Gain and output enable"]
    end
    DMA -->|"L, R samples in turn"| FIFO
    AMP --> L["Left driver"]
    AMP --> R["Right driver"]
    classDef rate fill:#dbeafe,stroke:#2563eb,color:#172554
    classDef analog fill:#dcfce7,stroke:#15803d,color:#14532d
    class SRC,CTRL rate
    class DAC,AMP analog
```

One **stereo frame** holds two simultaneous samples, left and right.
At 16 bits per channel it takes 4 bytes. At 48 kHz the computer sends
48 × 4 = **192 bytes per millisecond**. At 44.1 kHz, 441 frames must be sent
441 frames. In the [digital loopback](journal/usb.md#digital-loopback-at-441-khz) this is nine
packets of 44 frames and one of 45.

**DMA** moves samples from memory into the small codec queue as
space frees up in it. While DMA reads one block,
the processor prepares the next ones. If the write rate is constantly higher than the read
rate, any finite buffer will overflow. With the opposite mismatch,
the codec will at some point have nothing to play.

## How the resampler keeps tempo and pitch

Take as an example an input of 48,000 frames/s and a calculated consumption rate
of 46,875 frames/s. One second of music at the input must map to
exactly one second and 46,875 frames at the resampler output. For this, each
next output frame is taken **1.024 input frames** further on.
The actual consumption rate changes, so Koza refines the step
from the data margin ahead of DMA.

```mermaid
flowchart LR
    A["Frame 0<br/>position 0"] --> B["Frame 1<br/>position 1.024"]
    B --> C["Frame 2<br/>position 2.048"]
    C --> D["Frame 3<br/>position 3.072"]
```

Positions are counted along the input recording. Between samples 1 and 2,
software linear interpolation takes 97.6% of the value of the first
and 2.4% of the second. The weights are the same for the left and right channels.
If the buffer margin grows, Koza increases the step and consumes input
frames faster. If the margin shrinks, the step decreases.

## Where the hardware resampler works

In a separate experiment the processor adjusted the coefficient, and the codec did
the conversion. The source was zeros in memory. USB set the time
base through start-of-frame (SOF) markers. The analog output stayed closed.

```mermaid
flowchart TD
    ZERO["Digital silence in SRAM"] --> DMA["DMA"]
    DMA --> FIFO["TX FIFO"]
    FIFO --> HW["Codec hardware resampler"]
    HW --> STOP["DAC digital path<br/>Analog channels off"]
    SOF["USB SOF · time reference"] -.-> MEAS
    DMA -.->|"Block remainder"| MEAS["Consumption per USB interval"]
    FIFO -.->|"Words in queue"| MEAS
    MEAS -.-> CTRL["Processor · correction every 50 ms"]
    CTRL -.->|"Q2.30 coefficient"| HW
    classDef rate fill:#dbeafe,stroke:#2563eb,color:#172554
    class HW,CTRL rate
```

| Target over 1 000 USB intervals | Fixed step | With tracking |
|---|---:|---:|
| 44 100 stereo frames | 43 757 | 44 104 |
| 48 000 stereo frames | 47 518 | 48 003 |

Each cell shows the result of one run on T1.
[Method and limits of the measurements](journal/codec.md#hardware-tx-rate-tracking-at-441-and-48-khz).
To carry this scheme into live duplex, music, the microphone
and queue stability over long runs must be checked. Full correction of one
and the same mismatch must not be applied in both resamplers at once.

## What the DAC rate means

The USB rate is the number of input PCM frames per second.
The FIFO read rate depends on the codec mode. The DAC may do
additional resampling internally. So **46 875 Hz in the example does not set
the DAC upper limit**. The stock T1 advertises USB playback up
to 384 kHz. The internal conversion rate and the bandwidth of the analog
output need separate measurements.

The diagrams show block functions. The exact order of internal filters,
level control and analog stages on the die is not established.
