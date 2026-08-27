# Web UX lab

This static prototype is a fast place to explore Kobicards layouts at the Kobo
Libra Colour viewport (`1264 × 1680`). It is not an emulator and never defines
domain, scheduler or persistence behavior. Accepted interactions must be
implemented and tested in the shared C app and simulator.

Run it with:

```powershell
python -m http.server 4173 --directory uitest/web
node uitest/web/smoke.test.mjs
```

The lab deliberately avoids animation because the target is an e-ink screen.
