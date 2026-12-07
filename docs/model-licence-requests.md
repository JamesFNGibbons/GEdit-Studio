# Model licence requests: DRAFTS

Issue #38. **Nothing here has been sent, posted or opened.** These are drafts for the maintainer to edit and send, or
not. See [`MODELS.md`](MODELS.md) for the findings behind each request.

Notes before sending:

- Fill in `<…>` placeholders. Sign every message with your own name.
- Where an issue already asks the same question, prefer a short comment on it over a new issue. Several authors are
  getting many near-identical requests from commercial apps, and a pile-up of new issues is unwelcome.
- Ask for the licence to be stated **where the weights live** (model card, release note or LICENSE file). A public
  statement helps everyone, and a private yes is hard to cite later.
- Say clearly that GEdit is free, GPL and non-commercial. Don't promise anything about users' downstream use.

The common description used below:

> GEdit Studio is a free, open-source (GPL-3.0-or-later) macOS app for making DJ edits:
> https://github.com/JamesFNGibbons/GEdit-Studio. It has no paid tier. Stem separation runs locally on the user's Mac.
> We do not bundle model weights. A setup wizard shows each model's licence and credits, the user accepts, and the
> app downloads the original checkpoint from the author's own URL and converts it to ONNX on the user's machine.

---

## 1. ZFTurbo (Roman Solovyev): BS PolarFormer, SCNet XL, MDX23C, and hosting

**Send to:** a comment on the existing open issue
[MSST#259 "Licence for the BS PolarFormer weights (v1.0.20)"](https://github.com/ZFTurbo/Music-Source-Separation-Training/issues/259),
or one new issue on https://github.com/ZFTurbo/Music-Source-Separation-Training/issues. Related:
[#274](https://github.com/ZFTurbo/Music-Source-Separation-Training/issues/274) (SCNet XL, open),
[#254](https://github.com/ZFTurbo/Music-Source-Separation-Training/issues/254#issuecomment-5914058767) (BS-RoFormer ep_17
is MIT), [#264](https://github.com/ZFTurbo/Music-Source-Separation-Training/issues/264) (SCNet XL IHF is MIT),
[#245](https://github.com/ZFTurbo/Music-Source-Separation-Training/issues/245) (Mega 53 is MIT).

> **Title:** Licence for BS PolarFormer, SCNet XL and MDX23C checkpoints in a free GPL app
>
> Hi Roman,
>
> Thank you for MSST and for confirming MIT for the BS-RoFormer 4-stem (#254), SCNet XL IHF (#264) and Mega 53 (#245)
> checkpoints. We plan to use those in GEdit Studio, a free GPL-3.0 macOS app for DJ edits
> (https://github.com/JamesFNGibbons/GEdit-Studio). It has no paid tier and runs locally. We would credit "ZFTurbo" and
> include the MIT notice.
>
> Could you confirm the same for three more files you published?
>
> - `model_bs_polarformer_float16.ckpt` (v1.0.20)
> - `model_scnet_ep_54_sdr_9.8051.ckpt` (SCNet XL, v1.0.13)
> - `model_vocals_mdx23c_sdr_10.17.ckpt` (v1.0.0)
>
> Specifically:
>
> 1. Are these released under the MIT licence?
> 2. May GEdit download them from your release URLs on demand and convert them to ONNX on the user's Mac?
> 3. Optionally: may we host ONNX conversions (external-data weights) ourselves, with your credit and the MIT notice,
>    if that's easier on your bandwidth?
>
> A one-line note in the release descriptions saying which licence applies would help many people asking the same
> question. We understand you cannot speak for the training data, and we will tell our users that.
>
> Thank you,
> <name>

---

## 2. viperx: BS-RoFormer 1296 / 1297 (and Mel-Band ep_3005)

**Send to:** a comment on the existing open issue
[TRvlvr/model_repo#5](https://github.com/TRvlvr/model_repo/issues/5) (the same checkpoints, unanswered since it was
opened; also [#3](https://github.com/TRvlvr/model_repo/issues/3)). viperx's GitHub account
([playdasegunda](https://github.com/playdasegunda)) lists no contact details. The UVR Discord is the other known route:
send a DM there only if the issue gets no reply. Optionally cc Anjok07 via
[UVR](https://github.com/Anjok07/ultimatevocalremovergui), since TRvlvr hosts the files.

> Hi @playdasegunda (viperx), and the model_repo maintainers,
>
> Adding a non-commercial case to this question. I maintain GEdit Studio, a free, open-source (GPL-3.0) macOS app for
> DJ edits with no paid tier (https://github.com/JamesFNGibbons/GEdit-Studio). Separation runs locally on the user's
> Mac.
>
> Your `model_bs_roformer_ep_317_sdr_12.9755.ckpt` and `ep_368_sdr_12.9628.ckpt` are among the best vocal models
> available, but we could not find a licence for them, so we have left them out for now. Could you tell us:
>
> 1. Which licence applies to these checkpoints (and to `model_mel_band_roformer_ep_3005_sdr_11.4360.ckpt`)?
> 2. May GEdit download them on demand from this release URL and convert them to ONNX on the user's machine, with credit
>    to viperx?
> 3. Optionally: may we host the ONNX conversion ourselves, with credit?
>
> Even a short comment here, or a LICENSE file on the release, would settle it. If you'd rather they were not used
> outside UVR, that is fine too, and we will respect it.
>
> Thank you for your work,
> <name>

---

## 3. aufr33: Mel-Band RoFormer denoise models

**Send to:** there is no issue tracker for these files. Options: open an issue on MSST mentioning @aufr33 (the files are
hosted in [MSST release v.1.0.7](https://github.com/ZFTurbo/Music-Source-Separation-Training/releases/tag/v.1.0.7)), or
an issue on [aufr33/vocal-remover](https://github.com/aufr33/vocal-remover) (aufr33's own repo; less on-topic), or the UVR
Discord. No existing request was found.

> **Title:** Licence for the Mel-Band RoFormer denoise checkpoints (v.1.0.7), for a free GPL app
>
> Hi @aufr33,
>
> Thank you for the Mel-Band RoFormer denoise models
> (`denoise_mel_band_roformer_aufr33_sdr_27.9959.ckpt` and `..._aggr_sdr_27.9768.ckpt`, MSST release v.1.0.7).
>
> I maintain GEdit Studio, a free, open-source (GPL-3.0) macOS app for DJ edits with no paid tier
> (https://github.com/JamesFNGibbons/GEdit-Studio). We would like to offer your denoise model as an optional clean-up
> step after stem separation. It would run locally, with credit to you. We couldn't find a licence for the weights.
> Could you tell us:
>
> 1. Which licence applies to these checkpoints?
> 2. May GEdit download them on demand from the release URL and convert them to ONNX on the user's Mac?
> 3. Optionally: may we host the ONNX conversion ourselves, with credit?
>
> Thank you,
> <name>

---

## 4. anvuew: de-reverb, BS-RoFormer vocals, karaoke (already GPL-3.0)

**Send to:** email anvuew@gmail.com (anvuew gave this address publicly in
[karaoke_bs_roformer discussion #2](https://huggingface.co/anvuew/karaoke_bs_roformer/discussions/2)), or a discussion on
[anvuew/BS-RoFormer](https://huggingface.co/anvuew/BS-RoFormer/discussions). The licence is already clear, so this is
optional: a thank-you, plus a request to host converted files. anvuew writes in Chinese on some cards, so consider
adding a short Chinese summary.

> Subject: GEdit Studio (free GPL app): thank you, and a question about hosting ONNX conversions
>
> Hi anvuew,
>
> Thank you for releasing your BS-RoFormer vocal and de-reverb models under GPL-3.0. That makes them a natural fit for
> GEdit Studio, a free, open-source (GPL-3.0-or-later) macOS app for DJ edits
> (https://github.com/JamesFNGibbons/GEdit-Studio). We plan to offer `anvuew/BS-RoFormer` and your de-reverb models, with
> credit and the GPL notice, downloaded from your Hugging Face URLs and converted to ONNX on the user's Mac.
>
> Two small questions:
>
> 1. Would you mind if we also hosted the ONNX conversions ourselves (GPL-3.0, credited, with a link back to your
>    page)? We would publish the conversion script, so the "source" for the conversion stays available.
> 2. Can you say anything about the training data for `anvuew/BS-RoFormer` ("dataset by bascurtiz")? We only want to
>    describe it accurately to users.
>
> Thank you,
> <name>

---

## 5. Kimberley Jensen: Mel-Band RoFormer vocals (already MIT)

**Send to:** optional. Email KimberleyJensenOx1@gmail.com (in the
[repo README](https://github.com/KimberleyJensen/Mel-Band-Roformer-Vocal-Model)), or a comment on
[issue #24](https://github.com/KimberleyJensen/Mel-Band-Roformer-Vocal-Model/issues/24), which already asks about
training data. The licence is already MIT, and she has written "you are free to use these models and redistribute
them in any way you like" ([#18](https://github.com/KimberleyJensen/Mel-Band-Roformer-Vocal-Model/issues/18)). Only
send this if we want the training-data answer.

> Subject: Thank you for the MIT licence on MelBandRoformer, from GEdit Studio
>
> Hi Kimberley,
>
> Thank you for switching `KimberleyJSN/melbandroformer` to MIT. We plan to use it as the main vocal model in GEdit
> Studio, a free, open-source (GPL-3.0) macOS app for DJ edits (https://github.com/JamesFNGibbons/GEdit-Studio), with
> credit to you, downloaded from your Hugging Face page.
>
> One optional question: the README says the model was trained with more data than the paper, contributed by aufr33,
> Anjok and bascurtiz. Is there anything you can say about where that data came from (for example, whether it includes
> MUSDB18 or MoisesDB)? We only want our setup screen to describe it accurately. No worries if you can't say.
>
> Thank you,
> <name>

---

## 6. becruily: Deux and the Mel-Band models (non-commercial)

**Send to:** a discussion on [becruily/mel-band-roformer-deux](https://huggingface.co/becruily/mel-band-roformer-deux/discussions)
(the open [discussion #3 "License"](https://huggingface.co/becruily/mel-band-roformer-deux/discussions/3) has since been
answered by the CC BY-NC 4.0 tag), or the email on the model cards (caster87@abv.bg). Related:
[karaoke discussion #1](https://huggingface.co/becruily/mel-band-roformer-karaoke/discussions/1) ("use freely as long as
it's not commercial use").

> Hi becruily,
>
> Thank you for Deux and your other Mel-Band models. I maintain GEdit Studio, a free, open-source (GPL-3.0) macOS app for
> DJ edits with no paid tier (https://github.com/JamesFNGibbons/GEdit-Studio). Separation runs locally.
>
> We would like to offer Deux, and possibly your vocal/instrumental models, as an optional, opt-in download with
> credit. A few questions:
>
> 1. Does a free, non-commercial GPL app fit your "non-commercial" terms if the app downloads the weights from your
>    Hugging Face page and converts them on the user's Mac?
> 2. Your older models (vocals, instrumental, karaoke) have no licence tag. Could you add one (CC BY-NC 4.0 like Deux,
>    if that's your intent), so we can cite it?
> 3. Our users are DJs, and some play or release their edits commercially. We'd show your NC terms in the app and leave
>    that responsibility with the user. Is that acceptable to you?
>
> Thank you,
> <name>

---

## 7. starrytong (SCNet authors): no request needed

The official weights are already MIT, including permission to redistribute format-converted and ONNX versions
([SCNet#35](https://github.com/starrytong/SCNet/issues/35)). There is nothing to ask. Credit the SCNet paper
(arXiv 2401.13276) in the wizard. ZFTurbo, not starrytong, trained the SCNet XL / XL IHF checkpoints we plan to use (see
draft 1).

---

## 8. Demucs (Alexandre Défossez / Meta): do not send

The README says: "Do not write me to ask about it, I won't be able to clarify the situation further, either for MusDB
or Meta internal dataset" ([adefossez/demucs](https://github.com/adefossez/demucs)). The author has already said the
weights are "provided only for scientific purposes"
([facebookresearch/demucs#327](https://github.com/facebookresearch/demucs/issues/327),
[#508](https://github.com/facebookresearch/demucs/issues/508)). Respect that: send nothing, and keep htdemucs models
opt-in and labelled research-only. Meta has no public route for licensing these weights that we could find.

---

## 9. Apollo (Kai Li, Yi Luo): optional, for v1.3

**Send to:** a GitHub issue on [JusperLee/Apollo](https://github.com/JusperLee/Apollo/issues), or email
tsinghua.kaili@gmail.com (on Kai Li's public GitHub profile). The weights are already CC BY-SA 4.0
([HF card](https://huggingface.co/JusperLee/Apollo); made consistent with the repo in
[Apollo#31](https://github.com/JusperLee/Apollo/issues/31)). Only training data is open.

> **Title:** Using Apollo in a free GPL app; question about training data
>
> Hi Kai,
>
> Thank you for Apollo and for licensing it CC BY-SA 4.0. We plan to offer it as an optional MP3-restoration step in
> GEdit Studio, a free, open-source (GPL-3.0) macOS app for DJ edits (https://github.com/JamesFNGibbons/GEdit-Studio),
> downloaded from your Hugging Face page, converted to ONNX locally, with attribution, and with any converted file kept
> under CC BY-SA 4.0.
>
> The model card says it was trained on MUSDB18-HQ and MoisesDB, both of which have non-commercial terms. Is the
> released `pytorch_model.bin` trained only on those, or on other data as well? We'd like to describe it accurately to
> users.
>
> Thank you,
> <name>

---

## 10. unwa (pcunwa): HyperACE and other models (later, optional)

**Send to:** a discussion on [pcunwa/BS-Roformer-HyperACE](https://huggingface.co/pcunwa/BS-Roformer-HyperACE/discussions).
No existing licence request was found. Lower priority: the custom model code in those repos is also unlicensed.

> Hi unwa,
>
> Thank you for the HyperACE v2 models. They score very well on Multisong. I maintain GEdit Studio, a free, open-source
> (GPL-3.0) macOS app for DJ edits (https://github.com/JamesFNGibbons/GEdit-Studio). Could you add a licence to these
> repos, covering both the `.ckpt` weights and the `bs_roformer.py` code? And would you allow a free GPL app to download
> them from your page and convert them to ONNX locally, with credit to you?
>
> Thank you,
> <name>

---

## Not contacted: BS-RoFormer-SW

There is no one to ask. The trainers are unnamed ("shared weights"), the original host account has been deleted, and an
MSST contributor says the model comes from Apple's Logic Pro
([MSST#248](https://github.com/ZFTurbo/Music-Source-Separation-Training/issues/248)). We dropped it.
