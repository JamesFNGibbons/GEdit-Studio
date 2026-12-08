# Stem-separation and restoration models: licence review

Issue #38. Researched on 2026-12-07. This is a maintainer's working document, not legal advice.

**How to read this:** "none stated" means we found no licence from the person who trained the weights. A mirror's
licence tag does not count, because several re-hosts label weights "MIT" with no upstream basis (for example
[AEmotionStudio/roformer-models](https://huggingface.co/AEmotionStudio/roformer-models/blob/main/README.md) says
"MIT — same as all upstream model releases", and
[studio409/BSRoformer-SW-6Stem-GGUF](https://huggingface.co/studio409/BSRoformer-SW-6Stem-GGUF) inherits "MIT" from an
ONNX re-export of a checkpoint whose own host says `license: unknown`). "Unverified" means we could not confirm the claim
from a primary source. Re-check every row before release: licences on Hugging Face can change, and several authors
changed theirs during 2026.

Quality figures come from different test sets and are not directly comparable. "MUSDB" is the MUSDB18-HQ test set
(50 songs). "Multisong" is MVSep's 100-song set ([quality checker](https://mvsep.com/en/quality_checker)). Figures named
in a checkpoint's file name (for example `sdr_12.9755`) are the author's own validation set and are only useful for
comparing checkpoints from the same author.

## Models the app uses today

This is what `ai::ModelCatalogue` (`Source/AI/Separation/ModelCatalogue.cpp`) ships with. The app downloads only the
models of the quality the user picks, from pinned revisions, and checks every file's size and SHA-256. The ONNX files
come from [Ryan5453/unblend](https://huggingface.co/Ryan5453/unblend) (fp16 exports); Kim Vocal 2 comes from GitHub.
Sizes are in decimal units, as the app shows them.

| Model (as shown in the app) | Catalogue id | File | Size | Used by |
|---|---|---|---|---|
| HT Demucs (4 stems) | `htdemucs` | `htdemucs_fp16.onnx` | 85 MB | Fast |
| SCNet XL (4 stems) | `scnet-xl-wide-v5` | `scnet_xl_wide_v5_fp16.onnx` | 115 MB | Balanced (CPU only for now) |
| BS-RoFormer SW (6 stems) | `bs-roformer-sw` | `bs_roformer_sw_fp16.onnx` | 351 MB | Ultra: drums, bass, other, guitar, piano |
| BS-RoFormer anvuew (vocals) | `bs-roformer-anvuew` | `bs_roformer_anvuew_fp16.onnx` | 104 MB | Ultra: vocal ensemble (weight 0.5) |
| Mel-Band RoFormer Kim (vocals) | `melband-roformer-kim` | `melband_roformer_kim_fp16.onnx` | 474 MB | Ultra: vocal ensemble (weight 0.5) |
| MDX-Net Kim Vocal 2 | `mdx-kim-vocal-2` | `Kim_Vocal_2.onnx` | 67 MB | No tier (kept in the catalogue, not downloaded) |

| Quality | Stems | Download |
|---|---|---|
| **Fast** | Vocals, drums, bass, other, plus an instrumental (the mix minus the vocals) | 85 MB |
| **Balanced** | As Fast | 115 MB |
| **Ultra** (default) | As Fast, plus guitar and piano. BS-RoFormer SW's own vocals are not used; the vocals and instrumental come from the anvuew + Kim ensemble. Only the models the ticked stems need are run. Test-time augmentation is off for now. | 929 MB |

Every tier installed comes to about 1.1 GB. On Apple Silicon each model runs on the GPU (WebGPU, then Core ML) when an
on-device check finds it accurate, and on the CPU otherwise.

**This differs from the recommendations below.** The shipped Ultra tier still uses BS-RoFormer SW, which the review
advises against on provenance grounds, and Fast uses HT Demucs, which the review lists as research-only. For the
developer preview the models are chosen on quality; licensing is revisited before a public release (issue #38 stays
open).

## Summary

- **Explicitly licensed by the people who trained them:** Kim Mel-Band RoFormer (MIT), every anvuew model (GPL-3.0),
  starrytong's SCNet and SCNet-large (MIT), ZFTurbo's own checkpoints (MIT, confirmed in GitHub issues for named
  checkpoints), Apollo (CC BY-SA 4.0), becruily Deux (CC BY-NC 4.0).
- **No licence at all:** viperx BS-RoFormer 1296/1297 and Mel-Band, aufr33 denoise and karaoke, becruily's older
  models (stated as non-commercial in a reply, but no licence file), unwa (pcunwa) models, BS PolarFormer (asked, no
  reply yet).
- **Avoid:** BS-RoFormer-SW 6-stem. An MSST contributor says it is Apple's Logic Pro Stem Splitter model. That is
  unverified, but if it is true then nobody can license it to us.
- **Training data is the problem that no licence fixes.** Nearly every model here was trained partly or wholly on
  MUSDB18-HQ, whose maintainers say its academic-only terms
  [also apply to commercial inference with a pretrained model](https://github.com/sigsep/sigsep-mus-db/issues/87).
  GEdit is free, but its users may make commercial DJ edits with it.

## Model table

Column key: **DL+conv** = is downloading from the author's URL and converting on the user's Mac acceptable?
**Host?** = do we need permission to host a converted file ourselves?

| Model / checkpoint | Arch | Task / stems | Author | Weights hosted at | Code licence | Weight licence (source) | Training data and restrictions | Quality | DL+conv | Host? | Recommendation |
|---|---|---|---|---|---|---|---|---|---|---|---|
| **viperx BS-RoFormer "1297"** `model_bs_roformer_ep_317_sdr_12.9755.ckpt` | BS-RoFormer | vocals / instrumental | viperx ([playdasegunda](https://github.com/playdasegunda)), published via UVR | [TRvlvr/model_repo release `all_public_uvr_models`](https://github.com/TRvlvr/model_repo/releases/tag/all_public_uvr_models) | MIT ([lucidrains/BS-RoFormer](https://github.com/lucidrains/BS-RoFormer), [MSST](https://github.com/ZFTurbo/Music-Source-Separation-Training/blob/main/LICENSE)) | **None stated.** The repo has no LICENSE. Unanswered questions: [TRvlvr/model_repo#5](https://github.com/TRvlvr/model_repo/issues/5), [#3](https://github.com/TRvlvr/model_repo/issues/3) | Not disclosed (unverified) | Multisong vocals 10.87 ([MSST pretrained_models.md](https://github.com/ZFTurbo/Music-Source-Separation-Training/blob/main/docs/pretrained_models.md)). Bleedless/fullness not published | Unclear: legally the same as using any unlicensed file | Yes | **Avoid until viperx answers.** Ask |
| **viperx BS-RoFormer "1296"** `model_bs_roformer_ep_368_sdr_12.9628.ckpt` | BS-RoFormer | vocals / instrumental | viperx | same release | MIT | **None stated** (same issues) | Not disclosed (unverified) | Multisong not published (unverified). Community reports put it level with 1297 | Unclear | Yes | **Avoid until viperx answers** |
| viperx BS-RoFormer other `ep_937_sdr_10.5309` | BS-RoFormer | other | viperx | same release | MIT | **None stated** | Not disclosed | Multisong other 6.85 ([MSST](https://github.com/ZFTurbo/Music-Source-Separation-Training/blob/main/docs/pretrained_models.md)) | Unclear | Yes | Avoid |
| viperx Mel-Band RoFormer `ep_3005_sdr_11.4360` | Mel-Band RoFormer | vocals | viperx | same release | MIT | **None stated** | Not disclosed | Multisong vocals 9.67 | Unclear | Yes | Avoid (beaten by Kim, which is MIT) |
| **Kim Mel-Band RoFormer** `MelBandRoformer.ckpt` ("Kim vocal 2") | Mel-Band RoFormer | vocals / instrumental | Kimberley Jensen | [huggingface.co/KimberleyJSN/melbandroformer](https://huggingface.co/KimberleyJSN/melbandroformer) | No LICENSE in [GitHub repo](https://github.com/KimberleyJensen/Mel-Band-Roformer-Vocal-Model); architecture code MIT (lucidrains) | **MIT** (HF card, since 2026-04-22). The author also wrote: "you are free to use these models and redistribute them in any way you like" ([issue #18](https://github.com/KimberleyJensen/Mel-Band-Roformer-Vocal-Model/issues/18)). It was GPL-3.0 before that ([HF discussion #2](https://huggingface.co/KimberleyJSN/melbandroformer/discussions/2)) | "Trained with more data" than the paper, with data contributed by aufr33, Anjok and bascurtiz ([README](https://github.com/KimberleyJensen/Mel-Band-Roformer-Vocal-Model)). Exact sets undisclosed. Training-data questions are open in [#24](https://github.com/KimberleyJensen/Mel-Band-Roformer-Vocal-Model/issues/24) | Multisong vocals 10.98 | **Yes** | No (MIT allows it, with notice) | **Use** |
| **anvuew BS-RoFormer** `bs_roformer_ft1_anvuew_sdr_12.55.ckpt` (and `_sdr_12.45`) | BS-RoFormer | vocals / instrumental | anvuew | [huggingface.co/anvuew/BS-RoFormer](https://huggingface.co/anvuew/BS-RoFormer) (2026-04) | MIT (MSST) | **GPL-3.0** ([HF card](https://huggingface.co/anvuew/BS-RoFormer)) | "dataset by bascurtiz". Contents undisclosed | Own validation set only. **Multisong unverified**: we must measure it | **Yes** | No (GPL-3.0 allows it, with source/notice) | **Use with caveat:** benchmark it first |
| anvuew BS-RoFormer mag `bs_roformer_mag_anvuew.ckpt` | BS-RoFormer | vocals (magnitude-focused) | anvuew | [anvuew/BS_RoFormer_mag](https://huggingface.co/anvuew/BS_RoFormer_mag) | MIT | **GPL-3.0** (HF card) | Undisclosed | Unverified | Yes | No | Use with caveat (benchmark) |
| **BS PolarFormer** `model_bs_polarformer_float16.ckpt` | BS-RoFormer + PoPE | vocals / other | ZFTurbo / MVSep | [MSST release v1.0.20](https://github.com/ZFTurbo/Music-Source-Separation-Training/releases/tag/v1.0.20) | MIT | **None stated** for this file. Asked in [MSST#259](https://github.com/ZFTurbo/Music-Source-Separation-Training/issues/259), unanswered. ZFTurbo has said MIT for every other checkpoint he trained (see the ZFTurbo rows) | Undisclosed | Multisong vocals 11.00 | Probably, after confirmation | Yes until confirmed | **Use after ZFTurbo confirms.** Ask |
| becruily Mel-Band vocals / instrumental / karaoke / guitar / invert-clean | Mel-Band RoFormer | various | becruily | [huggingface.co/becruily](https://huggingface.co/becruily) | MIT | **None stated** on the cards. In reply to "under what license?" the author wrote: "You can use the model freely as long as it's not commercial use" ([karaoke discussion #1](https://huggingface.co/becruily/mel-band-roformer-karaoke/discussions/1)) | Undisclosed | Not published on the cards | Non-commercial only | Yes | Use with caveat, opt-in only. Ask |
| becruily **Deux** `becruily_deux.ckpt` | Mel-Band RoFormer | vocals + instrumental | becruily | [becruily/mel-band-roformer-deux](https://huggingface.co/becruily/mel-band-roformer-deux) | MIT | **CC BY-NC 4.0** (HF card). "For commercial: caster87@abv.bg" | Undisclosed | Card: vocals 11.37, instrumental 17.55. MVSep: vocals 11.35, instrumental 17.66 ([news](https://mvsep.com/en/news)) | Non-commercial only. Downstream commercial edits are a grey area | Yes (NC hosting is allowed with attribution, but ask) | Use with caveat, opt-in only |
| unwa (pcunwa) BS-RoFormer HyperACE v2 (vocals, inst) and other unwa models | BS-RoFormer variants (custom code) | vocals / instrumental | unwa | [huggingface.co/pcunwa](https://huggingface.co/pcunwa) | Custom `bs_roformer.py` in the repo, **no licence** | **None stated** | Undisclosed | v2 voc: Multisong vocals 11.40, bleedless 34.08, fullness 19.10 ([card](https://huggingface.co/pcunwa/BS-Roformer-HyperACE)) | Unclear | Yes | Avoid for now (the custom code is unlicensed too) |
| **ZFTurbo BS-RoFormer 4-stem** `model_bs_roformer_ep_17_sdr_9.6568.ckpt` | BS-RoFormer | bass / drums / vocals / other | ZFTurbo | [MSST release v1.0.12](https://github.com/ZFTurbo/Music-Source-Separation-Training/releases/tag/v1.0.12) | MIT | **MIT.** "I released this checkpoint under the MIT license" ([MSST#254 comment](https://github.com/ZFTurbo/Music-Source-Separation-Training/issues/254#issuecomment-5914058767)) | **MUSDB18-HQ only.** Academic-only terms ([sigsep](https://sigsep.github.io/datasets/musdb.html), [sigsep-mus-db#87](https://github.com/sigsep/sigsep-mus-db/issues/87)) | MUSDB avg 9.65 (bass 8.48, drums 11.61, vocals 11.08, other 7.44). Multisong avg 9.38 | **Yes** | No (MIT) | **Use with caveat** (MUSDB data) |
| **SCNet / SCNet-large** (official) | SCNet | 4 stems | starrytong (Tong et al.) | Google Drive links in the [SCNet README](https://github.com/starrytong/SCNet); mirror in [MSST v1.0.9](https://github.com/ZFTurbo/Music-Source-Separation-Training/releases/tag/v1.0.9) | MIT | **MIT.** "the released SCNet and SCNet-large pretrained weights are distributed under the MIT License … You are welcome to redistribute the original checkpoints and format-converted versions, including ONNX exports" ([SCNet#35](https://github.com/starrytong/SCNet/issues/35)) | MUSDB18(-HQ) | Large: MUSDB avg 9.70, Multisong 9.28. Small: MUSDB 9.03 | **Yes** | No | Use with caveat (MUSDB). Superseded by XL IHF |
| **SCNet XL** `model_scnet_ep_54_sdr_9.8051.ckpt` | SCNet | 4 stems | ZFTurbo | [MSST v1.0.13](https://github.com/ZFTurbo/Music-Source-Separation-Training/releases/tag/v1.0.13) | MIT | **MIT** by ZFTurbo's general statement ([#245](https://github.com/ZFTurbo/Music-Source-Separation-Training/issues/245#issuecomment-5834608838)). Not confirmed for this exact file: asked in [#274](https://github.com/ZFTurbo/Music-Source-Separation-Training/issues/274) | MUSDB18-HQ only | MUSDB avg 9.80, Multisong 9.72 | Yes | Ask, to be safe | Use with caveat. Prefer IHF |
| **SCNet XL IHF** `model_scnet_ep_36_sdr_10.0891.ckpt` | SCNet | 4 stems | ZFTurbo | [MSST v1.0.15](https://github.com/ZFTurbo/Music-Source-Separation-Training/releases/tag/v1.0.15) | MIT | **MIT.** Same answer as #254 ([MSST#264 comment](https://github.com/ZFTurbo/Music-Source-Separation-Training/issues/264#issuecomment-6764737109)) | MUSDB18-HQ training set only (release note) | MUSDB avg 10.08 (drums 11.82, bass 9.24, other 7.88, vocals 11.42). Avg bleedless 25.38, fullness 19.36. Multisong avg 9.93 | **Yes** | No (MIT) | **Use with caveat** (MUSDB data) |
| **MVSep Mega 53 stems** `mvsep_mega_model_bs_roformer_53_stems_v1.ckpt` | BS-RoFormer | 53 stems incl. guitar, piano, keys | ZFTurbo / MVSep | [MSST v1.0.21](https://github.com/ZFTurbo/Music-Source-Separation-Training/releases/tag/v1.0.21) (1.37 GB) | MIT | **MIT.** "I have released the model weights for 53-stem model under the MIT License … I do not hold the copyright to all audio data used to train this model" ([#245](https://github.com/ZFTurbo/Music-Source-Separation-Training/issues/245#issuecomment-5834608838)) | **Undisclosed** ([#255](https://github.com/ZFTurbo/Music-Source-Separation-Training/issues/255) asks) | Not published. The author says single stems may be weaker than specialised models and recommends 16 GB of VRAM | Yes | No | Use with caveat, as the optional guitar/piano source. Benchmark memory on Apple Silicon |
| **BS-RoFormer-SW** `BS-Rofo-SW-Fixed.ckpt` | BS-RoFormer | 6 stems: bass, drums, other, vocals, guitar, piano | **Disputed.** "SW" = "shared weights". MSST contributor lucellent: "SW model is property of Apple, it comes from Logic Pro" (unverified) | [enerjazzer/BS-ROFO-SW-Fixed](https://huggingface.co/enerjazzer/BS-ROFO-SW-Fixed). The original `jarredou` HF account is gone | MIT | **`license: unknown`** (host's own tag). Provenance thread: [MSST#248](https://github.com/ZFTurbo/Music-Source-Separation-Training/issues/248) | Unknown. If the Logic Pro claim is true, the weights are Apple's and covered by Logic Pro's licence | MVSep lists vocals 11.30 and high per-stem SDRs ([news/64](https://mvsep.com/news/64?lang=en)). Exact column mapping unverified | **No** | **No** | **Avoid.** Drop it from Ultra and Fast |
| **htdemucs** (`955717e8`) | Hybrid Transformer Demucs v4 | 4 stems | Alexandre Défossez / Meta | `dl.fbaipublicfiles.com/demucs/hybrid_transformer/` | MIT ([adefossez/demucs](https://github.com/adefossez/demucs)) | **Not MIT. "Provided only for scientific purposes"** ([facebookresearch/demucs#327](https://github.com/facebookresearch/demucs/issues/327)). "Weights are provided for research purpose!" ([#508](https://github.com/facebookresearch/demucs/issues/508)). README: "The license of the weights is not clear … Do not write me to ask about it" | MUSDB-HQ plus 800 Meta-internal songs | Multisong avg 9.16 | Research use only. Possible only as opt-in, with the user accepting the terms | Yes, and the author won't grant it | Use with caveat, opt-in only. Not in the default set |
| **htdemucs_ft** (4 fine-tuned single-stem models `f7e0c4bc`, `d12395a8`, `92cfc3b6`, `04573f0d`) | HT Demucs v4 | 4 stems (one model per stem) | Défossez / Meta | same | MIT | **Same as htdemucs** (scientific purposes only) | MUSDB-HQ plus 800 songs | MUSDB 9.0 ([README](https://github.com/adefossez/demucs)). Multisong drums 11.13, bass 11.96, other 5.85, vocals 8.38 | Opt-in only | Yes (won't be granted) | Use with caveat, opt-in only |
| **htdemucs_6s** (`5c90dfd2`) | HT Demucs v4 | 6 stems (adds guitar, piano) | Défossez / Meta | same | MIT | "Trained only on Meta internal dataset, which likely means CC-NC-BY license is applicable" ([README](https://github.com/adefossez/demucs)) | Meta internal | Multisong bass 11.22, drums 10.22, vocals 8.05. Piano is weak by common report | Non-commercial, opt-in | Yes | Avoid as default. Opt-in fallback for guitar/piano |
| **MDX23C** (ZFTurbo vocals `model_vocals_mdx23c_sdr_10.17`, MUSDB 4-stem `ep_168_sdr_7.0207`) | MDX23C (TFC-TDF v3) | vocals / other; 4 stems | ZFTurbo | [MSST v1.0.0](https://github.com/ZFTurbo/Music-Source-Separation-Training/releases/tag/v1.0.0), [v1.0.1](https://github.com/ZFTurbo/Music-Source-Separation-Training/releases/tag/v1.0.1) | MIT | MIT by ZFTurbo's general statement (#245). Not confirmed per file (unverified) | Vocals model: undisclosed. 4-stem: MUSDB18-HQ | Multisong vocals 10.17. 4-stem: MUSDB 7.15 | Yes | Ask | Not needed: RoFormers and SCNet beat it |
| MDX23C-8KFFT-InstVoc_HQ (UVR) | MDX23C | vocals / instrumental | Attributed to ZFTurbo for UVR (unverified) | [TRvlvr release](https://github.com/TRvlvr/model_repo/releases/tag/all_public_uvr_models) | MIT | **None stated** | Undisclosed | Not checked | Unclear | Yes | Avoid |
| anvuew de-reverb Mel-Band `dereverb_mel_band_roformer_anvuew_sdr_19.1729.ckpt` (+ `less_aggressive`, `mono_sdr_20.4029`) | Mel-Band RoFormer (fine-tuned from Kim) | vocal de-reverb | anvuew | [anvuew/dereverb_mel_band_roformer](https://huggingface.co/anvuew/dereverb_mel_band_roformer) | MIT | **GPL-3.0** (HF card) | Synthetic reverb on dry vocals (card). Base model Kim (MIT) | Own validation set only | **Yes** | No | **Use** (clean-up stage) |
| anvuew de-reverb BS-RoFormer `dereverb_bs_roformer_anvuew_sdr_22.5050.ckpt`; `dereverb_room` | BS-RoFormer | vocal de-reverb (stereo; mono room) | anvuew | [anvuew/dereverb_bs_roformer](https://huggingface.co/anvuew/dereverb_bs_roformer), [anvuew/dereverb_room](https://huggingface.co/anvuew/dereverb_room) | MIT | **GPL-3.0** (HF cards) | Synthetic (pyroomacoustics for `dereverb_room`) | MVSep reverb set: "DeReverb stereo by anvuew" vocals 4.28 vs MVSep's own 7.87 ([news](https://mvsep.com/en/news)); which file that is, is unverified | **Yes** | No | **Use** (clean-up stage) |
| anvuew karaoke BS-RoFormer | BS-RoFormer | lead / backing vocals | anvuew | [anvuew/karaoke_bs_roformer](https://huggingface.co/anvuew/karaoke_bs_roformer) | MIT | **GPL-3.0** (HF card) | "dataset by becruily". becruily's own models are non-commercial, so check | Unverified | Yes | No | Use with caveat (later feature) |
| aufr33 Mel-Band **denoise** / denoise aggressive | Mel-Band RoFormer | denoise | aufr33 | [MSST v.1.0.7](https://github.com/ZFTurbo/Music-Source-Separation-Training/releases/tag/v.1.0.7) | MIT | **None stated** (unverified: nothing found) | Undisclosed | Own validation 27.99 / 27.98 | Unclear | Yes | **Ask aufr33.** Until then, no denoise by default |
| aufr33 + viperx Mel-Band karaoke | Mel-Band RoFormer | lead / backing vocals | aufr33, viperx | TRvlvr release | MIT | **None stated** | Undisclosed | Own validation 10.20 | Unclear | Yes | Avoid (use anvuew's GPL karaoke) |
| Sucial de-reverb/echo Mel-Band | Mel-Band RoFormer | de-reverb / de-echo | SUC-DriverOld | [Sucial/Dereverb-Echo_Mel_Band_Roformer](https://huggingface.co/Sucial/Dereverb-Echo_Mel_Band_Roformer) | MIT | **CC BY-NC-SA 4.0** (HF card) | Undisclosed | Multisong-style 10.01 (MSST table) | Non-commercial, opt-in | Yes | Not needed (anvuew is GPL) |
| **Apollo** `pytorch_model.bin` | Apollo (band-sequence, GAN) | MP3 / codec restoration (v1.3) | Kai Li, Yi Luo (Tsinghua / Tencent AI Lab) | [huggingface.co/JusperLee/Apollo](https://huggingface.co/JusperLee/Apollo) | **CC BY-SA 4.0** (GitHub, made consistent with HF in [Apollo#31](https://github.com/JusperLee/Apollo/issues/31)) | **CC BY-SA 4.0** ([HF card](https://huggingface.co/JusperLee/Apollo)) | **MUSDB18-HQ + MoisesDB.** MoisesDB is CC BY-NC-SA 4.0 ([moises-db](https://github.com/moises-ai/moises-db)) | Paper only ([arXiv 2409.08514](https://arxiv.org/abs/2409.08514)) | **Yes** | No (BY-SA allows it; the converted file stays BY-SA) | **Use with caveat** for v1.3 (training data). CC BY-SA 4.0 is one-way compatible with GPLv3 |
| "Apollo universal" `apollo_model_uni.ckpt` | Apollo | codec restoration | Unknown (community fine-tune) | HF Spaces such as [patriotyk/Apollo](https://huggingface.co/spaces/patriotyk/Apollo) | CC BY-SA 4.0 | **None stated**, author unclear | Unknown | Unknown | No | No | Avoid |
| MVSep 2026 models: BS Roformer 124 bands (vocals 12.33), PolarFormer 124 bands (12.02), karaoke 124 bands | BS-RoFormer variants | vocals etc. | MVSep team | Not released. Paid on mvsep.com ([news, Oct 2026](https://mvsep.com/en/news)) | n/a | Proprietary service | n/a | Best-in-class on Multisong | n/a | n/a | Not available. Ignore |

### Code and tools used for conversion

| Component | Licence | Source | Notes |
|---|---|---|---|
| lucidrains/BS-RoFormer (BS and Mel-Band RoFormer) | MIT | [repo](https://github.com/lucidrains/BS-RoFormer) | Architecture used by every RoFormer checkpoint above |
| ZFTurbo/Music-Source-Separation-Training | MIT (added Nov 2024, [#90](https://github.com/ZFTurbo/Music-Source-Separation-Training/issues/90)) | [LICENSE](https://github.com/ZFTurbo/Music-Source-Separation-Training/blob/main/LICENSE) | Model definitions and configs. `models/sub_roformer` carries its own MIT licence (ArchiMickey) |
| ZFTurbo/MSS_ONNX_TensorRT (`export_to_onnx.py`, `models_without_stft/`) | MIT | [repo](https://github.com/ZFTurbo/MSS_ONNX_TensorRT) | The export scripts live here, **not** in MSST. STFT-free variants exist for BS/Mel RoFormer, HT Demucs and MDX23C, **but not SCNet**: we would write that ourselves |
| sevagh/demucs.onnx | MIT | [repo](https://github.com/sevagh/demucs.onnx) | C++ ONNX Runtime Demucs |
| mixxxdj/demucs (GSoC 2025 ONNX export fork) | MIT | [repo](https://github.com/mixxxdj/demucs), [Mixxx blog](https://mixxx.org/news/2025-10-27-gsoc2025-demucs-to-onnx-dhunstack/) | The export fork is MIT. Mixxx itself is GPL-2.0-or-later, which is compatible with us either way. Whether the C++ integration has shipped in Mixxx is unverified |

## Legal reasoning (for the maintainer, not a lawyer)

Nothing here is legal advice, and nobody has tested most of these questions in court. Copyright in trained weights,
and whether a model is a derivative of its training data, are both unsettled in every major jurisdiction. Read this
as "how risky is each choice", not "this is allowed".

### 1. GPL-3.0 and weights downloaded separately

GEdit's GPL covers GEdit's code. Weights that the user downloads separately at run time are not part of the program we
convey. They are data the program processes, like an audio file. The GPL FAQ treats the output and input data of a
program as outside the licence. So a weight file with a non-GPL licence (MIT, CC BY-SA, even CC BY-NC) does not
"infect" GEdit, and GEdit does not relicense it. The weights keep their own licence.

Two edge cases need care:

- **What we ship ourselves must be GPL-compatible.** The ONNX graph we ship is generated by MIT code (MSS_ONNX_TensorRT)
  from MIT architecture code. With weights stored externally it holds no trained parameters, so it is our own work
  under MIT/GPL. That only holds if the export really leaves *every* trained tensor out of the graph. Small constants
  such as band-split indices and mel filterbanks come from the config, not training, but check that no learned buffer
  is folded into the graph.
- **If we ever host weights, we are distributing them.** MIT, GPL-3.0 and CC BY-SA 4.0 weights can sit alongside a GPL
  app (CC BY-SA 4.0 is declared one-way compatible with GPLv3). CC BY-NC weights could be hosted for a non-commercial
  project, but they are not GPL-compatible. That is fine only while they stay a separate, optional download, never
  bundled into a release.

### 2. The user accepting research-only terms

For htdemucs ("scientific purposes only"), the wizard can show the author's exact words and ask the user to accept.
That moves the decision to the person actually using the weights, which is the honest position. It does not make the
use fit within the terms. A DJ making an edit to play or sell is probably not doing "scientific" work. So:

- Research-only models should be **opt-in**, and never part of a default preset that people will click through.
- The wizard text must not over-promise. Say "the author provides these weights for research only; you are responsible
  for how you use them", not "you may use these".
- A click-through is weak protection for *us* if GEdit's defaults steer people into breaching terms. Keep
  research-only and unlicensed models out of the defaults.

### 3. Non-commercial training data and a free GPL app

Most models here learned partly from MUSDB18-HQ (academic use only; some tracks CC BY-NC-SA) or MoisesDB
(CC BY-NC-SA). On 2026-10-21 a sigsep (MUSDB) maintainer answered "yes, they are" when asked whether the dataset's
restrictions also apply to commercial inference with a pretrained model
([sigsep-mus-db#87](https://github.com/sigsep/sigsep-mus-db/issues/87)). That is the dataset owner's view, not a court
ruling, but it is the most direct statement we have.

What this means for us:

- **GEdit itself is non-commercial.** It is free, with no revenue. Distributing a GPL app that *can* download these
  models is low risk, and the model authors (ZFTurbo, starrytong) have explicitly said MIT while leaving the
  training-data question to the user.
- **GEdit's users may be commercial.** DJs get paid for gigs, and some sell or release edits. The GPL also lets anyone
  sell GEdit. We cannot promise that MUSDB-trained models are clean for commercial use, and we should not try. The
  wizard should say plainly: "Trained on datasets licensed for non-commercial research. Whether using the results
  commercially is allowed is not settled."
- There is no high-quality open stem model trained only on commercially licensed audio. Every alternative has either
  the same training data or undisclosed data. "Undisclosed" is not cleaner, just less visible.
- The stems are made from the user's own tracks, which carry their own copyright. That is a much larger issue for a
  DJ edit than the training data, and it is the user's responsibility. A one-line reminder in the wizard is
  reasonable.

### 4. Why converting on the user's Mac avoids redistribution

Copyright and most licence conditions are triggered by copying and distributing. If GEdit's servers never hold or send
the weights:

- The user downloads the original file from the author's own URL, under whatever terms the author offers there. That
  is exactly what the author published it for.
- The conversion to ONNX external data happens on the user's machine for the user's own use. It is a private format
  change, comparable to the user converting a file themselves. We do not distribute the converted file.
- We are not a re-host, so we cannot cause the kind of licence laundering seen on Hugging Face mirrors.

It also has practical advantages. Authors keep their download counts and can withdraw a model. If a model's status
changes, we change one URL and one wizard entry.

### 5. Remaining risks

- **Unlicensed is not permission.** With no licence, default copyright applies (if weights are copyrightable at all).
  Making the download one click from inside GEdit arguably *induces* use. Downloading on demand lowers our exposure;
  it does not remove it. Keep unlicensed models out until their authors answer.
- **Weights of unknown origin.** BS-RoFormer-SW shows how a widely mirrored, "MIT"-tagged checkpoint can turn out to be
  someone else's proprietary model. If the Logic Pro claim is right, using it would mean circumventing Apple's
  licence. Pin checksums and record the provenance of everything we offer.
- **Changing terms.** Authors change licences (Kim went GPL-3.0 to MIT; Apollo went from NC-SA to BY-SA) and URLs
  disappear (jarredou). Pin each download by SHA-256 and re-check licences before each release.
- **Running pickled checkpoints.** `.ckpt` and `.bin` files are Python pickles and can execute code when loaded. A local
  converter must not `torch.load` them without restriction. Use `weights_only=True` or a pickle-free reader, and verify
  SHA-256 before parsing. This also argues for asking authors for safetensors or for permission to host converted
  files.
- **Converter dependencies.** Converting locally needs a Python/PyTorch toolchain on the user's Mac, or a native
  converter we write. That is an engineering cost, and a reason the "host with permission" path is worth asking for.
- **Training-data claims** (section 3) can't be fixed by any author's permission.
- **Platform rules.** If GEdit is ever distributed through the Mac App Store, Apple's rules on downloading executable
  code do not apply to model data, but the wizard/terms flow should still be reviewed then.

## Recommended model sets

### Default "Ultra" (ensemble per stem)

| Stem | Models | Licence basis |
|---|---|---|
| Vocals | Kim Mel-Band RoFormer + anvuew BS-RoFormer ft1 (anvuew only if it benchmarks well; otherwise Kim plus the vocals output of SCNet XL IHF) | MIT; GPL-3.0 |
| Drums, bass, other | SCNet XL IHF + ZFTurbo BS-RoFormer 4-stem (ep_17) | MIT (ZFTurbo, #264 / #254) |
| Guitar, piano (if Ultra keeps 6 stems) | MVSep Mega 53 (`guitar`, `piano` stems), subtracted from "other" | MIT (ZFTurbo, #245) |
| Clean-up (optional) | anvuew de-reverb (Mel-Band or BS-RoFormer). **No denoise by default** until aufr33 answers | GPL-3.0 |

Changes from the planned set: **BS-RoFormer-SW is removed** (provenance). **htdemucs_ft becomes opt-in**, not default
(research-only, and the author won't discuss it). **viperx BS-RoFormer is swapped for anvuew BS-RoFormer** until viperx
replies. Upgrades to add once authors confirm: BS PolarFormer (vocals 11.00) and viperx 1297 in the vocal ensemble;
aufr33 denoise in clean-up.

Expected cost: SCNet XL IHF averages about 10.1 SDR on MUSDB against about 9.6 for the 4-stem BS-RoFormer. The ensemble
plus test-time augmentation should land near the planned quality for drums and bass. Vocals with Kim (10.98 Multisong)
lose little against viperx 1297 (10.87). Measure all of this before release.

### Default "Fast"

**SCNet XL IHF, single pass, 4 stems** (MIT). If Fast must give 6 stems, add a Mega 53 guitar/piano pass. Mega 53 is
heavy (1.37 GB, "at least 16 GB of VRAM" recommended), so benchmark it on an 8 GB / 16 GB Apple Silicon Mac first.
Otherwise Fast is 4 stems only.

### Opt-in "research / non-commercial" pack

Behind its own wizard page and an explicit acceptance: htdemucs, htdemucs_ft and htdemucs_6s (research-only), becruily
Deux (CC BY-NC 4.0). Never preselected.

### Fallback built only from clearly licensed weights

Every model in the Ultra and Fast defaults above already has an explicit licence from the person who trained it, so the
defaults *are* the clearly licensed set: Kim (MIT), anvuew (GPL-3.0), SCNet XL IHF / BS-RoFormer ep_17 / Mega 53 (MIT,
ZFTurbo), starrytong SCNet-large (MIT) as a spare, and Apollo (CC BY-SA 4.0) for v1.3. Be clear about what "clearly
licensed" means: **the weights are licensed; the training data is not clean.** No high-quality stem model exists whose
weights *and* training data are both permissively licensed. If the project ever needs that, the only route is training
its own model on commercially licensed multitracks, which is out of scope.

## Authors to contact

Drafts are in [`model-licence-requests.md`](model-licence-requests.md). Priority order:

1. **ZFTurbo:** confirm BS PolarFormer, SCNet XL (non-IHF) and the MDX23C checkpoints are MIT, and ask permission to host
   ONNX conversions.
2. **viperx:** BS-RoFormer 1296/1297 (no licence anywhere, several unanswered requests).
3. **aufr33:** denoise models (needed for the clean-up stage).
4. **anvuew:** already GPL-3.0. Only ask about hosting converted files and a safetensors copy, and say thank you.
5. **Kimberley Jensen:** already MIT. Courtesy note and a question about training-data provenance.
6. **becruily:** non-commercial. Ask whether a free GPL app counts, and for a written licence.
7. **starrytong (SCNet):** already MIT with hosting allowed. No request needed; credit them.
8. **Demucs:** the author asks not to be contacted. Don't send anything; treat it as research-only.
9. **Apollo authors (Kai Li):** CC BY-SA 4.0 already. Optional question on training data before v1.3.
