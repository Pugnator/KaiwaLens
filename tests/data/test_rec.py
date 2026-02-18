#!/usr/bin/env python3
"""Diagnostic: test recognition model with dynamic vs padded width."""
import cv2, numpy as np, onnxruntime as ort

img = cv2.imread(r"E:\Dropbox\Dev\IBM-PC\Win32\KaiwaLens\tests\data\ocr_test.png")
# Crop box[3]: (23.9, 35.25) to (309.1, 59.73)
crop = img[35:60, 24:309]
print(f"Crop: {crop.shape}")

# Resize to height=48 keeping aspect
h, w = crop.shape[:2]
new_w = int(round(48 * w / h))
resized = cv2.resize(crop, (new_w, 48))
print(f"Resized: {resized.shape}")

# Normalize (ImageNet)
mean = [0.485, 0.456, 0.406]
std_ = [0.229, 0.224, 0.225]


def preprocess(image):
    inp = image.astype(np.float32) / 255.0
    r = (inp[:, :, 2] - mean[0]) / std_[0]
    g = (inp[:, :, 1] - mean[1]) / std_[1]
    b = (inp[:, :, 0] - mean[2]) / std_[2]
    return np.stack([r, g, b])[np.newaxis].astype(np.float32)


def ctc_decode(probs, dictionary):
    seq_len = probs.shape[1]
    prev = 0
    chars = []
    confs = []
    for t in range(seq_len):
        logits = probs[0, t]
        best = int(np.argmax(logits))
        max_logit = logits[best]
        conf = 1.0 / np.sum(np.exp(logits - max_logit))
        if best != 0 and best != prev:
            chars.append(best)
            confs.append(conf)
        prev = best
    text = "".join(dictionary[i - 1] for i in chars if 0 <= i - 1 < len(dictionary))
    avg_conf = float(np.mean(confs)) if confs else 0.0
    return text, avg_conf


# Load dict
with open(
    r"E:\Dropbox\Dev\IBM-PC\Win32\KaiwaLens\build\bin\models\ppocr\ppocr_keys_v1.txt",
    "r",
    encoding="utf-8",
) as f:
    dictionary = [l.strip() for l in f.readlines()]
print(f"Dict size: {len(dictionary)}")

sess = ort.InferenceSession(
    r"E:\Dropbox\Dev\IBM-PC\Win32\KaiwaLens\build\bin\models\ppocr\rec.onnx"
)

# Test 1: Dynamic width, ImageNet norm
tensor1 = preprocess(resized)
print(f"Dynamic tensor: {tensor1.shape}")
out1 = sess.run(None, {sess.get_inputs()[0].name: tensor1})
probs1 = out1[0]
text1, conf1 = ctc_decode(probs1, dictionary)
print(f'ImageNet norm: text="{text1}" conf={conf1:.6f} out_shape={probs1.shape}')

# Inspect raw output for first few timesteps
print(
    f"Output value range: min={probs1.min():.6f} max={probs1.max():.6f} mean={probs1.mean():.6f}"
)
# Check if output looks like logits or already softmax
for t in [0, 1, 2, probs1.shape[1] // 2, probs1.shape[1] - 1]:
    row = probs1[0, t]
    top5 = np.argsort(row)[-5:][::-1]
    row_sum = row.sum()
    print(
        f'  t={t}: sum={row_sum:.4f} top5={[(int(i), f"{row[i]:.6f}") for i in top5]}'
    )

# Check if output is already softmax (should sum to ~1.0)
print(f"  Row 0 sum: {probs1[0,0].sum():.6f} (softmax=~1.0, logits=large)")


# Test 2: Simple norm
def preprocess_simple(image):
    inp = image.astype(np.float32) / 255.0
    r = (inp[:, :, 2] - 0.5) / 0.5
    g = (inp[:, :, 1] - 0.5) / 0.5
    b = (inp[:, :, 0] - 0.5) / 0.5
    return np.stack([r, g, b])[np.newaxis].astype(np.float32)


tensor2 = preprocess_simple(resized)
out2 = sess.run(None, {sess.get_inputs()[0].name: tensor2})
text2, conf2 = ctc_decode(out2[0], dictionary)
print(f'Simple norm:   text="{text2}" conf={conf2:.6f}')

# Check output name
print(f"Output name: {sess.get_outputs()[0].name}")
# If name contains "softmax", output is already probabilities!
