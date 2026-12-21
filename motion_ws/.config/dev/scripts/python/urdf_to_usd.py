from pathlib import Path
from tempfile import TemporaryDirectory

import xacro

from pxr import Usd, UsdPhysics

from isaacsim.asset.importer.urdf import (
    URDFImporter,
    URDFImporterConfig,
)


package_path = Path("/app/src/lemodel/so101_description")

dof_variants = [5, 6]
gripper_variants = ["follower", "compliant"]

for dof in dof_variants:
    for gripper_type in gripper_variants:
        xacro_path = package_path / f"urdf/robots/so101_{dof}dof.urdf.xacro"
        usd_path = package_path / f"usd/{dof}dof/{gripper_type}"

        usd_path.mkdir(parents=True, exist_ok=True)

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

        with TemporaryDirectory() as temp_dir:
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
                        "name": "so101_description",
                        "path": str(package_path),
                    },
                ],
            )

            output_path = URDFImporter(config).import_urdf()

        # Enable the PhysX variant.
        stage = Usd.Stage.Open(str(output_path))

        if not stage:
            raise RuntimeError(f"Failed to open generated USD: {output_path}")

        root_prim = stage.GetDefaultPrim()
        physics = root_prim.GetVariantSet("Physics")

        if "physx" not in physics.GetVariantNames():
            raise RuntimeError("PhysX variant not available")

        if not physics.SetVariantSelection("physx"):
            raise RuntimeError("Failed to select PhysX variant")

        stage.Load()

        # Validate the articulation.
        articulation_roots = [
            prim
            for prim in stage.Traverse()
            if prim.HasAPI(UsdPhysics.ArticulationRootAPI)
        ]

        if len(articulation_roots) != 1:
            raise RuntimeError("Expected exactly one articulation root")

        stage.GetRootLayer().Save()

        print(f"Generated USD: {output_path}")
