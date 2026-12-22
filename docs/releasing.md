# Releasing

Releases are built by [`.github/workflows/release.yml`](../.github/workflows/release.yml) when you push a version tag.
It runs unit tests, builds a **signed APK and AAB**, verifies the signature, and publishes a GitHub Release with
generated notes, SHA-256 checksums and the R8 mapping file.

## One-time setup

1. **Create a release keystore** (keep it and its passwords somewhere safe; losing it means you can never update
   installed apps signed with it):

   ```sh
   keytool -genkeypair -v -keystore lightspot-release.jks -alias lightspot \
     -keyalg RSA -keysize 4096 -validity 10000
   ```

2. **Add repository secrets** (Settings → Secrets and variables → Actions):

   | Secret | Value |
   |---|---|
   | `KEYSTORE_BASE64` | `base64 -i lightspot-release.jks \| pbcopy` (macOS) or `base64 -w0 lightspot-release.jks` (Linux) |
   | `KEYSTORE_PASSWORD` | the keystore password |
   | `KEY_ALIAS` | `lightspot` (the alias you chose) |
   | `KEY_PASSWORD` | the key password |

   The workflow fails early, naming any secret that is missing. Never commit the keystore.

## Cutting a release

```sh
git tag v1.0.0
git push origin v1.0.0
```

- `v1.0.0` is published as a normal release; a tag with a hyphen, like `v1.0.0-beta.1`, is marked **pre-release**.
- `versionName` is the tag without the leading `v`. `versionCode` is the workflow run number, which always increases.
- Assets: `LightSpot-<tag>.apk`, `LightSpot-<tag>.aab`, `mapping-<tag>.txt`, `SHA256SUMS.txt`.

Keep the mapping file for each release to deobfuscate crash stack traces.

## How signing works

`app/build.gradle.kts` picks the release signing key in this order:

1. **`key.properties`** in the project root, if the file exists (for signing locally).
2. **Environment variables** `KEYSTORE_PATH`, `KEYSTORE_PASSWORD`, `KEY_ALIAS`, `KEY_PASSWORD` (used by GitHub Actions).
3. **Neither**: `assembleRelease` still works and produces an unsigned APK so local and CI builds are unaffected.

### Signing locally

Create `key.properties` in the project root (git-ignored; never commit it):

```properties
storeFile=/absolute/path/to/lightspot-release.jks
storePassword=your-keystore-password
keyAlias=lightspot
keyPassword=your-key-password
```

Then run `./gradlew :app:assembleRelease`. Version values can be overridden with `-PversionName=... -PversionCode=...`.
