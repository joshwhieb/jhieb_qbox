gs_create_dymod(arm_gicv3_its)

target_include_directories(
    arm_gicv3_its PUBLIC
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/qemu-components/irq-ctrl/arm_gicv3/include>
  )

target_include_directories(
    arm_gicv3_its PUBLIC
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/qemu-components/global_peripheral_initiator/include>
  )
