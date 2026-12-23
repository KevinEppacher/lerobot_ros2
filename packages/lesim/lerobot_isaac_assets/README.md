# LeRobot Isaac Assets

Offline OpenUSD package for Isaac's bundled Python. The development Compose
service mounts this package read-only and supplies pxr. The internal CLI
dispatches robot composition, task layering and validation. Robot layers
reuse the calibrated camera and Action Graph templates. Task roots own ROS
instance settings. Run the [builder workflow and tests](../../../docs/isaac_builder.md)
from the checkout.

## Checking cached NVIDIA payloads

For an offline check including remote payloads, supply a local OpenUSD
resolver mirror. The default file resolver searches for paths such as
`https:/omniverse-content-production.s3-us-west-2.amazonaws.com/Assets/...`
under the search root. The mirror must include nested USD layers and textures.
Set `USD_MIRROR` to its absolute host directory and run from the checkout.

```bash
docker compose -f docker/dev/compose.yaml run --rm --no-deps -T \
  -v "$USD_MIRROR:/tmp/mirror:ro" -e PXR_AR_DEFAULT_SEARCH_PATH=/tmp/mirror \
  isaac-builder -m lerobot_isaac_assets.cli validate-task --task builder_test.usda
```

A deferred-payload message means the check covered only available content.
