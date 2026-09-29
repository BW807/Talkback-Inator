import io
import logging
import wave

import numpy as np
import openai
from flask import Flask, request, send_file, jsonify
from scipy.signal import resample_poly

logging.basicConfig(level=logging.INFO, format='%(asctime)s - %(levelname)s - %(message)s')

app = Flask(__name__)

# Provide your own open AI key.
# https://platform.openai.com/api-keys
client = openai.OpenAI(api_key="")

# For my specific application, I like to apply this robotic voice to make it more fun.
# This can be turned off by the convenient boolean "robotvoice".

robotvoice = True

def apply_robotic_audio_effect(wav_bytes, carrier_freq=45.0, blend=0.65):
    """
    Applies ring modulation to PCM audio data to create a metallic, robotic voice effect.
    - carrier_freq: Modulation frequency in Hz (30Hz–60Hz works best for classic sci-fi robots).
    - blend: Ratio between modulated audio and original audio (0.0 = clean, 1.0 = heavy robot).
    """
    with wave.open(io.BytesIO(wav_bytes), 'rb') as wav_in:
        params = wav_in.getparams()
        frames = wav_in.readframes(wav_in.getnframes())

    # Convert binary buffer to float32 numpy array to prevent overflow during signal math
    samples = np.frombuffer(frames, dtype=np.int16).astype(np.float32)

    # Generate time array and carrier sine wave for Ring Modulation
    sample_rate = params.framerate
    t = np.arange(len(samples)) / float(sample_rate)
    carrier = np.sin(2.0 * np.pi * carrier_freq * t)

    # Modulate signal and blend with raw audio
    modulated = samples * carrier
    robotic_signal = ((1.0 - blend) * samples) + (blend * modulated)

    # Normalize audio to prevent clipping
    max_amp = np.max(np.abs(robotic_signal))
    if max_amp > 0:
        robotic_signal = (robotic_signal / max_amp) * 32767.0

    robotic_samples = robotic_signal.astype(np.int16)

    # Re-encode back to WAV
    out_io = io.BytesIO()
    with wave.open(out_io, 'wb') as wav_out:
        wav_out.setparams(params)
        wav_out.writeframes(robotic_samples.tobytes())

    return out_io.getvalue()


def resample_to_16k(raw_wav_bytes):
    # Resamples a 24kHz WAV byte stream to 16kHz.
    with wave.open(io.BytesIO(raw_wav_bytes), 'rb') as wav_in:
        n_channels = wav_in.getnchannels()
        sampwidth = wav_in.getsampwidth()
        framerate = wav_in.getframerate()
        frames = wav_in.readframes(wav_in.getnframes())

    if framerate == 16000:
        return raw_wav_bytes

    audio_samples = np.frombuffer(frames, dtype=np.int16)
    resampled_samples = resample_poly(audio_samples, 2, 3).astype(np.int16)

    out_io = io.BytesIO()
    with wave.open(out_io, 'wb') as wav_out:
        wav_out.setnchannels(n_channels)
        wav_out.setsampwidth(sampwidth)
        wav_out.setframerate(16000)
        wav_out.writeframes(resampled_samples.tobytes())

    return out_io.getvalue()


@app.route('/health', methods=['GET'])
def health_check():
    return jsonify({"status": "ok", "pipeline": "Whisper -> GPT-5-nano -> Robotic TTS-1"}), 200


@app.route('/voice-assistant', methods=['POST'])
def voice_assistant():
    """
    3-Stage Robotic Voice Pipeline:
    1. Transcribe incoming WAV using Whisper-1.
    2. Prompt LLM with a strict robotic persona.
    3. Synthesize response using TTS-1, downsample to 16kHz, and apply ring modulation filter.
    """
    try:
        audio_bytes = request.data
        if not audio_bytes or len(audio_bytes) < 44:
            logging.warning("Received invalid or empty audio payload.")
            return jsonify({"error": "No valid audio payload received"}), 400

        logging.info(f"Received {len(audio_bytes)} bytes from ESP32.")

        input_audio_stream = io.BytesIO(audio_bytes)
        input_audio_stream.name = "input.wav"

        # --- STAGE 1: Speech-to-Text (Whisper) ---
        logging.info("Stage 1/3: Transcribing audio with Whisper...")
        stt_response = client.audio.transcriptions.create(
            model="whisper-1",
            file=input_audio_stream
        )
        user_prompt = stt_response.text
        logging.info(f"User Prompt: '{user_prompt}'")

        if not user_prompt.strip():
            user_prompt = "Audio unclear. State query again."

        # --- STAGE 2: LLM Text Processing ---
        # This is where the fun settings are like model and AI prompt.
        # nano was chosen by default for being very cheap.
        logging.info("Stage 2/3: Prompting LLM...")
        llm_response = client.chat.completions.create(
            model="gpt-5-nano",
            messages=[
                {
                    "role": "system",
                    "content": ("You are an AI voice assistant. Be friendly and don't say more than what is necessary to answer my questions.")
                },
                {"role": "user", "content": user_prompt}
            ]
        )
        ai_text = llm_response.choices[0].message.content
        logging.info(f"AI Response Text: '{ai_text}'")

        # --- STAGE 3: Text-to-Speech + Audio Processing ---
        logging.info("Stage 3/3: Synthesizing and modulating speech...")
        tts_response = client.audio.speech.create(
            model="tts-1",

            voice="onyx",
            input=ai_text,
            response_format="wav"
        )

        # Downsample 24kHz -> 16kHz
        # This is necessary otherwise it will sound like a chipmunk
        resampled_wav = resample_to_16k(tts_response.content)

        if robotvoice:
            resampled_wav = apply_robotic_audio_effect(resampled_wav, carrier_freq=45.0, blend=0.65)

        logging.info("Streaming modulated response WAV back to ESP32...")
        return send_file(
            io.BytesIO(resampled_wav),
            mimetype="audio/wav",
            as_attachment=False,
            download_name="response.wav"
        )

    except openai.APIError as e:
        logging.error(f"OpenAI API Error: {e}")
        return jsonify({"error": f"OpenAI API Error: {str(e)}"}), 502
    except Exception as e:
        logging.exception("Unexpected error in voice pipeline.")
        return jsonify({"error": str(e)}), 500


if __name__ == '__main__':
    # This is a proof of concept, so we use debug mode since it is assumed you are using this as an individual on a private home network
    app.run(host='0.0.0.0', port=5000, debug=True)