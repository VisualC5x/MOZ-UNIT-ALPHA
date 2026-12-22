#pragma once
#include <Geode/Geode.hpp>
// member list taken from xdBot's practice fix, limited to fields that exist in 2.2081 and 2.2091
#define MOZ_FIELDS(X) \
    X(m_accelerationOrSpeed) \
    X(m_affectedByForces) \
    X(m_canPlaceCheckpoint) \
    X(m_changedDirectionsTime) \
    X(m_checkpointTimeout) \
    X(m_collidedBottomMaxY) \
    X(m_collidedLeftMaxX) \
    X(m_collidedObject) \
    X(m_collidedRightMinX) \
    X(m_collidedTopMinY) \
    X(m_collidingWithLeft) \
    X(m_collidingWithRight) \
    X(m_collidingWithSlopeId) \
    X(m_collisionLogBottom) \
    X(m_collisionLogLeft) \
    X(m_collisionLogRight) \
    X(m_collisionLogTop) \
    X(m_controlsDisabled) \
    X(m_currentSlope) \
    X(m_currentSlope2) \
    X(m_currentSlopeYVelocity) \
    X(m_dashAngle) \
    X(m_dashRing) \
    X(m_dashStartTime) \
    X(m_dashX) \
    X(m_dashY) \
    X(m_decreaseBoostSlide) \
    X(m_disablePlayerSqueeze) \
    X(m_enable22Changes) \
    X(m_fallSpeed) \
    X(m_fallStartY) \
    X(m_fixGravityBug) \
    X(m_fixRobotJump) \
    X(m_flashTime) \
    X(m_followRelated) \
    X(m_gameModeChangedTime) \
    X(m_gravity) \
    X(m_gravityMod) \
    X(m_groundObjectMaterial) \
    X(m_groundYVelocity) \
    X(m_gv0123) \
    X(m_hasEverJumped) \
    X(m_hasGlow) \
    X(m_hasGroundParticles) \
    X(m_hasShipParticles) \
    X(m_holdingButtons) \
    X(m_holdingLeft) \
    X(m_holdingRight) \
    X(m_iconRequestID) \
    X(m_ignoreDamage) \
    X(m_inputsLocked) \
    X(m_isAccelerating) \
    X(m_isBall) \
    X(m_isBallRotating) \
    X(m_isBeingSpawnedByDualPortal) \
    X(m_isBird) \
    X(m_isCollidingWithSlope) \
    X(m_isCurrentSlopeTop) \
    X(m_isDart) \
    X(m_isDashing) \
    X(m_isDead) \
    X(m_isGoingLeft) \
    X(m_isHidden) \
    X(m_isLocked) \
    X(m_isMoving) \
    X(m_isOnGround) \
    X(m_isOnIce) \
    X(m_isOnSlope) \
    X(m_isOutOfBounds) \
    X(m_isPlatformer) \
    X(m_isRobot) \
    X(m_isRotating) \
    X(m_isSecondPlayer) \
    X(m_isShip) \
    X(m_isSideways) \
    X(m_isSliding) \
    X(m_isSpider) \
    X(m_isSwing) \
    X(m_isUpsideDown) \
    X(m_jumpBuffered) \
    X(m_jumpRelatedAC2) \
    X(m_justPlacedStreak) \
    X(m_landParticlesAngle) \
    X(m_lastActivatedPortal) \
    X(m_lastCheckpointTime) \
    X(m_lastCollisionBottom) \
    X(m_lastCollisionLeft) \
    X(m_lastCollisionRight) \
    X(m_lastCollisionTop) \
    X(m_lastFlipTime) \
    X(m_lastGroundObject) \
    X(m_lastGroundedPos) \
    X(m_lastJumpTime) \
    X(m_lastLandTime) \
    X(m_lastPortalPos) \
    X(m_lastSpiderFlipTime) \
    X(m_leftPressedFirst) \
    X(m_mainLayer) \
    X(m_maybeCanRunIntoBlocks) \
    X(m_maybeIsColliding) \
    X(m_maybeIsVehicleGlowing) \
    X(m_maybeLastGroundObject) \
    X(m_maybeReducedEffects) \
    X(m_maybeReverseSpeed) \
    X(m_maybeSavedPlayerFrame) \
    X(m_objectSnappedTo) \
    X(m_onFlyCheckpointTries) \
    X(m_particleSystems) \
    X(m_pendingCheckpoint) \
    X(m_platformerXVelocity) \
    X(m_playEffects) \
    X(m_playerFollowFloats) \
    X(m_playerSpeed) \
    X(m_playerSpeedAC) \
    X(m_playerStreak) \
    X(m_position) \
    X(m_preLastGroundObject) \
    X(m_quickCheckpointMode) \
    X(m_reverseSync) \
    X(m_rotateObjectsRelated) \
    X(m_rotateSpeed) \
    X(m_rotationSpeed) \
    X(m_scaleXRelated2) \
    X(m_scaleXRelated3) \
    X(m_scaleXRelated4) \
    X(m_scaleXRelated5) \
    X(m_shouldTryPlacingCheckpoint) \
    X(m_slopeAngle) \
    X(m_slopeAngleRadians) \
    X(m_slopeEndTime) \
    X(m_slopeRotation) \
    X(m_slopeSlidingMaybeRotated) \
    X(m_slopeStartTime) \
    X(m_slopeVelocity) \
    X(m_snapDistance) \
    X(m_speedMultiplier) \
    X(m_stateBoostX) \
    X(m_stateBoostY) \
    X(m_stateDartSlide) \
    X(m_stateFlipGravity) \
    X(m_stateForce) \
    X(m_stateForceVector) \
    X(m_stateHitHead) \
    X(m_stateJumpBuffered) \
    X(m_stateNoAutoJump) \
    X(m_stateOnGround) \
    X(m_stateRingJump) \
    X(m_stateScale) \
    X(m_swapColors) \
    X(m_totalTime) \
    X(m_touchedCustomRing) \
    X(m_touchedGravityPortal) \
    X(m_touchedPad) \
    X(m_touchedRing) \
    X(m_touchedRings) \
    X(m_touchingRings) \
    X(m_trailingParticleLife) \
    X(m_unk50C) \
    X(m_unk648) \
    X(m_unk958) \
    X(m_unkA29) \
    X(m_unkA99) \
    X(m_unkAngle1) \
    X(m_unkBool5) \
    X(m_unkUnused) \
    X(m_unkUnused2) \
    X(m_useLandParticles0) \
    X(m_vehicleSize) \
    X(m_wasJumpBuffered) \
    X(m_wasOnSlope) \
    X(m_wasRobotJump) \
    X(m_wasTeleported) \
    X(m_yStart) \
    X(m_yVelocity) \
    X(m_yVelocityBeforeSlope) \
    X(m_yVelocityRelated)

struct Snapshot {
#define X(n) std::remove_cvref_t<decltype(std::declval<PlayerObject&>().n)> n{};
    MOZ_FIELDS(X)
#undef X
    cocos2d::CCPoint position;
    float rotation = 0;
    void save(PlayerObject* p) {
#define X(n) n = p->n;
        MOZ_FIELDS(X)
#undef X
        position = p->getPosition();
        rotation = p->getRotation();
    }
    void apply(PlayerObject* p) const {
#define X(n) p->n = n;
        MOZ_FIELDS(X)
#undef X
        p->setPosition(position);
        p->setRotation(rotation);
    }
};
