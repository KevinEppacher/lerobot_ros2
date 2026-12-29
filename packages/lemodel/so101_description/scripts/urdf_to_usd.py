#!/usr/bin/env python3
import argparse
from itertools import product
from pathlib import Path
from tempfile import TemporaryDirectory

import usdex.core
import xacro
from ament_index_python.packages import get_package_prefix, get_package_share_directory

PACKAGE = "so101_description"


def convert(
    dof: int,
    gripper_type: str,
    output_dir: Path,
) -> None:
    # The importer is optional outside the Motion development image.
    from isaacsim.asset.importer.urdf import URDFImporter, URDFImporterConfig
    from pxr import Usd, UsdPhysics, UsdUtils

    package_path = Path(get_package_share_directory(PACKAGE))
    name = f"so101_{dof}dof"
    destination = output_dir / f"{dof}dof/{gripper_type}"
    destination.mkdir(parents=True, exist_ok=True)
    xacro_path = package_path / f"urdf/robots/{name}.urdf.xacro"
    print(f"Generating SO-101 {dof}-DOF with {gripper_type} gripper")

    robot_description = xacro.process_file(
        str(xacro_path),
        mappings={
            "robot_type": "follower",
            "gripper_type": gripper_type,
            "backend": "isaac",
            "use_wrist_camera": "true",
        },
    )

    usdex.core.activateDiagnosticsDelegate()
    usdex.core.setDiagnosticsLevel(usdex.core.DiagnosticsLevel.eWarning)

    # Import into an empty directory so the importer never increments the name.
    with TemporaryDirectory(dir=destination) as temp_dir:
        usd_path = Path(temp_dir)
        urdf_path = Path(temp_dir) / f"so101_{dof}dof.urdf"
        urdf_path.write_text(robot_description.toxml(), encoding="utf-8")

        config = URDFImporterConfig(
            urdf_path=str(urdf_path),
            usd_path=str(usd_path),
            fix_base=True,
            merge_fixed_joints=False,
            merge_mesh=False,
            collision_from_visuals=True,
            collision_type="Convex Decomposition",
            joint_drive_type="force",
            joint_target_type="position",
            override_joint_stiffness=20.0,
            override_joint_damping=2.0,
            ros_package_paths=[
                {
                    "name": PACKAGE,
                    "path": str(package_path),
                },
            ],
        )

        output_path = URDFImporter(config).import_urdf()

        output = Path(output_path)
        if output != usd_path / name / f"{name}.usda":
            raise RuntimeError(f"Unexpected importer output: {output}")

        # Enable the PhysX variant.
        stage = Usd.Stage.Open(str(output_path))

        if not stage:
            raise RuntimeError(f"Failed to open generated USD: {output_path}")

        root_prim = stage.GetDefaultPrim()
        if not root_prim or root_prim.GetName() != name:
            raise RuntimeError(f"Expected default prim /{name}")
        physics = root_prim.GetVariantSet("Physics")

        if "physx" not in physics.GetVariantNames():
            raise RuntimeError("PhysX variant not available")

        if not physics.SetVariantSelection("physx"):
            raise RuntimeError("Failed to select PhysX variant")

        stage.Load()

        # Validate the articulation.
        articulation_roots = [
            prim
            for prim in Usd.PrimRange(root_prim)
            if prim.HasAPI(UsdPhysics.ArticulationRootAPI)
        ]

        if len(articulation_roots) != 1:
            raise RuntimeError("Expected exactly one articulation root")

        if not stage.GetRootLayer().Save():
            raise RuntimeError(f"Failed to save {output}")

        missing = UsdUtils.ComputeAllDependencies(str(output))[2]
        if stage.GetCompositionErrors() or missing:
            raise RuntimeError(
                f"Invalid composition or missing dependencies: {missing}"
            )

        current = destination / name
        backup = destination / f".{name}.previous"
        if backup.exists():
            raise RuntimeError(f"Check previous interrupted conversion at {backup}")
        if current.exists():
            current.rename(backup)
        try:
            output.parent.rename(current)
        except OSError:
            if backup.exists():
                backup.rename(current)
            raise
        if backup.exists():
            backup.rename(usd_path / "previous")
        print(f"Converted {name} ({gripper_type})")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="Convert SO-101 Xacro to PhysX USD.")
    parser.add_argument("--dof", type=int, choices=(5, 6))
    parser.add_argument("--gripper-type", choices=("follower", "compliant"))
    parser.add_argument("--all", action="store_true", help="Generate all four variants")
    parser.add_argument(
        "--output-dir",
        type=Path,
        default=Path("usd"),
        help="Output root for all variants (default: ./usd)",
    )
    args = parser.parse_args()
    output_dir = args.output_dir.resolve()
    if output_dir.is_relative_to(Path(get_package_prefix(PACKAGE)).resolve()):
        parser.error("Choose an --output-dir outside the package installation prefix")
    if args.all and not (args.dof or args.gripper_type):
        variants = list(product((5, 6), ("follower", "compliant")))
    elif args.dof and args.gripper_type and not args.all:
        variants = [(args.dof, args.gripper_type)]
    else:
        parser.error("Specify --all or both --dof and --gripper-type")

    for dof, gripper in variants:
        convert(dof, gripper, output_dir)
