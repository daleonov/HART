#pragma once

#include <cmath>
#include <cstdint>
#include <limits>
#include <ostream>
#include <random>
#include <vector>

#include "hart_cliconfig.hpp"
#include "hart_exceptions.hpp"
#include "signals/hart_signal.hpp"

namespace hart
{

/// @brief Produces deterministic sparse ternary velvet noise.
/// @details Each grid interval contains exactly one unit pulse per channel, at a
/// uniformly random frame and with an equally likely sign of -1 or +1. All other
/// samples are zero. Grid boundaries are floor-rounded from time to frames, so
/// fractional frame intervals retain the requested long-term pulse density.
/// The expected power spectrum is white, and long-term RMS is
/// \f( \sqrt {pulsesPerSecond / sampleRateHz} \f).
///
/// The grid is common across channels. Each channel draws its pulse position and
/// polarity independently. To stagger channel grids, you may do
/// `VelvetNoise (...) >> TimeShift (...).atChannels (...)`.
/// @ingroup Signals
template <typename SampleType>
class VelvetNoise :
    public Signal<SampleType, VelvetNoise<SampleType>>
{
public:
    /// @brief Creates a velvet-noise signal.
    /// @param pulsesPerSecond Pulse rate per channel, positive and finite.
    /// Must not exceed the sample rate supplied to prepare().
    /// @param randomSeed RNG seed, defaulting to the CLI-configured seed.
    /// @throws hart::ValueError if the pulse rate is nonpositive or nonfinite.
    VelvetNoise (double pulsesPerSecond = 1000.0, uint_fast32_t randomSeed = CLIConfig::getInstance().getRandomSeed()) :
        m_pulsesPerSecond (pulsesPerSecond),
        m_randomSeed (randomSeed),
        m_randomNumberGenerator (randomSeed)
    {
        if (! std::isfinite (pulsesPerSecond) || pulsesPerSecond <= 0.0)
            HART_THROW_OR_RETURN_VOID (ValueError, "VelvetNoise: pulsesPerSecond must be positive and finite");
    }

    bool supportsNumChannels (size_t /* numChannels */) const override { return true; }

    bool supportsSampleRate (double sampleRateHz) const override
    {
        return std::isfinite (sampleRateHz) && sampleRateHz >= m_pulsesPerSecond;
    }

    /// @brief Sets the sample rate and channel count and restarts the sequence.
    /// @throws 'hart::SampleRateError' if the sample rate is invalid or below the pulse rate.
    /// @throws 'hart::ValueError' if a grid interval cannot be represented in frames.
    void prepare (double sampleRateHz, size_t numOutputChannels, size_t /* maxBlockSizeFrames */) override
    {
        if (! supportsSampleRate (sampleRateHz))
            HART_THROW_OR_RETURN_VOID (SampleRateError, "VelvetNoise: sample rate must be finite and at least pulsesPerSecond");

        const long double intervalFrames = static_cast<long double> (sampleRateHz) / m_pulsesPerSecond;

        if (intervalFrames >= static_cast<long double> (std::numeric_limits<size_t>::max()))
            HART_THROW_OR_RETURN_VOID (ValueError, "VelvetNoise: grid interval is too long");

        this->setNumChannels (numOutputChannels);
        m_sampleRateHz = sampleRateHz;
        m_pulseOffsets.resize (numOutputChannels);
        m_pulseSigns.resize (numOutputChannels);
        reset();
    }

    void renderNextBlock (AudioBuffer<SampleType>& output) override
    {
        output.fillWith (SampleType (0));

        for (size_t frame = 0; frame < output.getNumFrames(); ++frame)
        {
            if (m_frameInInterval == m_intervalLength)
                startNextInterval();

            for (size_t channel = 0; channel < this->getNumChannels(); ++channel)
                if (m_frameInInterval == m_pulseOffsets[channel])
                    output[channel][frame] = m_pulseSigns[channel];

            ++m_frameInInterval;
        }
    }

    /// @brief Restarts the random sequence and grid at time zero.
    void reset() override
    {
        m_randomNumberGenerator.seed (m_randomSeed);
        m_nextInterval = 0;
        m_intervalLength = 0;
        m_frameInInterval = 0;
    }

    void represent (std::ostream& stream) const override
    {
        stream << "VelvetNoise (" << m_pulsesPerSecond << ", " << m_randomSeed << ")";
    }

private:
    void startNextInterval()
    {
        // Snap the bounds before drawing offsets. Snapping individual fractional
        // pulse positions could put pulses from adjacent intervals on the same frame.
        // Evaluate each boundary from the grid index to avoid accumulating timing error.
        const long double start = std::floor (static_cast<long double> (m_nextInterval) * m_sampleRateHz / m_pulsesPerSecond);
        const long double stop = std::floor ((static_cast<long double> (m_nextInterval) + 1) * m_sampleRateHz / m_pulsesPerSecond);

        m_intervalLength = static_cast<size_t> (stop - start);
        m_frameInInterval = 0;
        ++m_nextInterval;

        std::uniform_int_distribution<size_t> offset (0, m_intervalLength - 1);

        for (size_t channel = 0; channel < this->getNumChannels(); ++channel)
        {
            m_pulseOffsets[channel] = offset (m_randomNumberGenerator);
            m_pulseSigns[channel] = (m_randomNumberGenerator() & 1u) ? SampleType (1) : SampleType (-1);
        }
    }

    const double m_pulsesPerSecond;
    const uint_fast32_t m_randomSeed;
    std::mt19937 m_randomNumberGenerator;
    double m_sampleRateHz = 0.0;
    uint64_t m_nextInterval = 0;
    size_t m_intervalLength = 0;
    size_t m_frameInInterval = 0;
    std::vector<size_t> m_pulseOffsets;
    std::vector<SampleType> m_pulseSigns;
};

HART_SIGNAL_DECLARE_ALIASES_FOR (VelvetNoise)

}  // namespace hart
