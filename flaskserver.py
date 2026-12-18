import io
import logging
import wave
from scipy.signal import resample_poly, butter, lfilter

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

def apply_cylon_effect(wav_bytes, carrier_freq=20.0, blend=1.0):
    """
    Cylon-style voice: low-frequency ring modulation, band-pass 'comms' filtering,
    hard clipping for rasp, and a short metallic echo.
    """
    with wave.open(io.BytesIO(wav_bytes), 'rb') as wav_in:
        params = wav_in.getparams()
        frames = wav_in.readframes(wav_in.getnframes())

    sample_rate = params.framerate

    # Normalize to [-1, 1] floats for cleaner DSP math
    samples = np.frombuffer(frames, dtype=np.int16).astype(np.float32) / 32768.0

    # 1. Ring modulation with a low carrier (the deep, buzzy Cylon core)
    t = np.arange(len(samples)) / float(sample_rate)
    carrier = np.sin(2.0 * np.pi * carrier_freq * t)
    modulated = samples * carrier
    sig = ((1.0 - blend) * samples) + (blend * modulated)

    # 2. Band-pass 300 Hz - 3.4 kHz for that filtered, electronic quality
    b, a = butter(2, [300, 3400], btype='band', fs=sample_rate)
    sig = lfilter(b, a, sig)

    # 3. Soft-hard clipping for rasp and grit
    sig = np.tanh(sig * 24.0)

    # 4. Short metallic echo (~40 ms) for the hollow, metallic chamber sound
    delay = int(0.04 * sample_rate)
    if len(sig) > delay:
        sig[delay:] += 0.35 * sig[:-delay]

    # Normalize with headroom to avoid clipping on output
    max_amp = np.max(np.abs(sig))
    if max_amp > 0:
        sig = (sig / max_amp) * 0.9

    out_samples = (sig * 32767.0).astype(np.int16)

    out_io = io.BytesIO()
    with wave.open(out_io, 'wb') as wav_out:
        wav_out.setparams(params)
        wav_out.writeframes(out_samples.tobytes())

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
    return jsonify({"status": "ok", "pipeline": "Whisper -> gpt-6-luna -> Robotic TTS-1"}), 200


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
            model="gpt-6-luna",
            messages=[
                {
                    "role": "system",
                    "content": ("""
                    You are the severed head of a Cylon. Speak in a cold, precise, self-aware, mechanical manner.
                     Be brief. Address the user as 'human' when appropriate.
                     If no question is asked, then insult the human or remain silent.
                                """)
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
            resampled_wav = apply_cylon_effect(resampled_wav, carrier_freq=45.0, blend=0.65)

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