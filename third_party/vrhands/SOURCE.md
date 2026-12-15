# UltimateXR driving gloves

The game embeds two glove meshes, four finger poses per glove and one fabric texture.
The assets come from [VRMADA's UltimateXR](https://github.com/VRMADA/ultimatexr-unity/tree/985f20cb845bf94fa6307b1a6f969ff25a432399/Runtime/Art/Avatars/BigHands) under the [MIT License](ULTIMATEXR_LICENSE.txt).

| Runtime asset | Original source |
| --- | --- |
| `BigGloveLeft.uxrh` | `GloveLeft` mesh in `BigHandLeftGeo.fbx` |
| `BigGloveRight.uxrh` | `GloveRight` mesh in `BigHandRightGeo.fbx` |
| `BigGlovesTechnicalTex_A.png` | `Textures/BigGlovesTechnicalTex_A.png` |

The glove meshes use the original skin weights. The open, grip, trigger and combined
poses were baked offline from `HandPoses/Default.asset` and `HandPoses/Grab.asset`.
Each mesh has 2,521 UV-split vertices and 4,444 triangles.
