"""
Cadence Pulse Windows x64 Python Example (English + Arabic with BARQ)

Run from the repository root:
    python windows/example_python.py
"""
import ctypes
import os
import wave

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DLL_PATH = os.path.join(REPO_ROOT, "windows", "cadence_pulse_x64.dll")
BARQ_DLL = os.path.join(REPO_ROOT, "windows", "barq.dll")
BARQ_MODEL = os.path.join(REPO_ROOT, "barq", "barq.tash")
EN_MODEL = os.path.join(REPO_ROOT, "voices", "en", "cadence_hnm.bin")
EN_DICT = os.path.join(REPO_ROOT, "voices", "en", "cadence_hnm_dict.bin")
AR_MODEL = os.path.join(REPO_ROOT, "voices", "ar", "cadence_hnm_ar.bin")


def save_wav(path: str, pcm_ptr, num_samples: int, sr: int = 16000) -> None:
    raw = ctypes.string_at(pcm_ptr, num_samples * 2)
    with wave.open(path, "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(sr)
        wf.writeframes(raw)


def main() -> None:
    lib = ctypes.CDLL(DLL_PATH)

    # English API bindings
    lib.cadence_create.argtypes = [ctypes.c_char_p, ctypes.c_char_p]
    lib.cadence_create.restype = ctypes.c_void_p
    lib.cadence_destroy.argtypes = [ctypes.c_void_p]
    lib.cadence_set_voice_by_name.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
    lib.cadence_set_voice_by_name.restype = ctypes.c_int
    lib.cadence_synthesize_buffer.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.POINTER(ctypes.c_int)]
    lib.cadence_synthesize_buffer.restype = ctypes.POINTER(ctypes.c_int16)
    lib.cadence_free_buffer.argtypes = [ctypes.POINTER(ctypes.c_int16)]

    # Arabic API bindings
    lib.cadence_ar_create.argtypes = [ctypes.c_char_p]
    lib.cadence_ar_create.restype = ctypes.c_void_p
    lib.cadence_ar_destroy.argtypes = [ctypes.c_void_p]
    lib.cadence_ar_set_voice_by_name.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
    lib.cadence_ar_set_voice_by_name.restype = ctypes.c_int
    lib.cadence_ar_init_barq.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_char_p]
    lib.cadence_ar_init_barq.restype = ctypes.c_int
    lib.cadence_ar_synthesize_auto_buffer.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.POINTER(ctypes.c_int)]
    lib.cadence_ar_synthesize_auto_buffer.restype = ctypes.POINTER(ctypes.c_int16)
    lib.cadence_ar_free_buffer.argtypes = [ctypes.POINTER(ctypes.c_int16)]

    # 1. English synthesis (Daniel)
    eng_en = lib.cadence_create(EN_MODEL.encode("utf-8"), EN_DICT.encode("utf-8"))
    if not eng_en:
        raise RuntimeError("Failed to load English voicebank")
    lib.cadence_set_voice_by_name(eng_en, b"Daniel")
    n_en = ctypes.c_int(0)
    pcm_en = lib.cadence_synthesize_buffer(
        eng_en,
        b"Hello from Cadence Pulse on Windows! Zero neural bloat, pure C99 audio.",
        ctypes.byref(n_en),
    )
    if pcm_en and n_en.value > 0:
        save_wav("cadence_en_demo.wav", pcm_en, n_en.value)
        lib.cadence_free_buffer(pcm_en)
        print(f"Wrote cadence_en_demo.wav ({n_en.value / 16000.0:.2f}s)")
    lib.cadence_destroy(eng_en)

    # 2. Arabic synthesis with automatic BARQ diacritization (Tariq)
    eng_ar = lib.cadence_ar_create(AR_MODEL.encode("utf-8"))
    if not eng_ar:
        raise RuntimeError("Failed to load Arabic voicebank")
    rc = lib.cadence_ar_init_barq(eng_ar, BARQ_DLL.encode("utf-8"), BARQ_MODEL.encode("utf-8"))
    if rc != 0:
        raise RuntimeError(f"Failed to initialize BARQ (rc={rc})")
    lib.cadence_ar_set_voice_by_name(eng_ar, b"Tariq Cadence Pulse")
    n_ar = ctypes.c_int(0)
    ar_text = "مرحبا بكم في محرك كادنس بالس الصوتي. هذا اختبار باللغة العربية مع التشكيل التلقائي."
    pcm_ar = lib.cadence_ar_synthesize_auto_buffer(eng_ar, ar_text.encode("utf-8"), ctypes.byref(n_ar))
    if pcm_ar and n_ar.value > 0:
        save_wav("cadence_ar_demo.wav", pcm_ar, n_ar.value)
        lib.cadence_ar_free_buffer(pcm_ar)
        print(f"Wrote cadence_ar_demo.wav ({n_ar.value / 16000.0:.2f}s)")
    lib.cadence_ar_destroy(eng_ar)


if __name__ == "__main__":
    main()
