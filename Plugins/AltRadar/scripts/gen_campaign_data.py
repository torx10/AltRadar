"""Generate data/CampaignData.h: the campaign route and the area graph.

    python scripts/gen_campaign_data.py <objectives dir> <PoE2 csv dir> data/CampaignData.h <domistae dir>

<objectives dir>: Campaign/Data/Objectives of FurkanCodes/POE2Radar (MIT), itself built from
domistae/poe2-leveling (MIT) at its patch-0.5 commit 90739c2: act1..act4.json and interludes.json,
in route order. PATCH_055 brings those up to domistae's 0.5.5 route.
<PoE2 csv dir>: the game's tables as CSV, from scripts/export_game_data.mjs or repoe-fork/dat-export
(current/poe2/heuristics/csv). From 1.0 the Interludes are left out and Acts 5-6 are built from
the quest objectives. Tables used: WorldAreas, QuestFlags, Quest, QuestStates, NPCs,
MonsterVarieties, PassiveSkills, PassiveSkillQuestStaticRewards.
<domistae dir>: a checkout of domistae/poe2-leveling; its act pages give each zone's visual cue.
"""
import csv
import html.parser
import glob
import json
import re
import sys
from collections import Counter

CHAPTERS = ['act1', 'act2', 'act3', 'act4', 'interludes']

# Steps the quest flags mark done (any of the flags); Act 1 checked against a character that
# finished it. Bosses and rewards the flags name; the end-of-act talks end with The Hooded One, whose flag
# the game itself requires before "Travel East". Candlemass is left out: two Ogham Manor boss flags
# exist and which is his is not known.
DONE_FLAGS = {
    # Talk and pick-up steps: the flag the next QuestStates step needs, i.e. the one this step sets.
    'act1.riverbank.speak-wounded-man': ['SamuelDyingWords'],
    'act1.clearfell-town.speak-renly-for-gem': ['MillerRewardTaken', 'MudBurrowerQuestReceived'],
    'act1.clearfell-town.speak-una-after-cemetery': ['RingOfTheCountUsed'],
    'act1.clearfell-town.speak-hooded-one-after-cemetery': ['UnaFindTheSeedSeen'],
    'act1.freythorn.activate-small-altars': ['CanopyQuestBossAltarSeen'],
    'act1.clearfell-town.claim-ominous-charm': ['OminousAltarsQuestRewardTaken'],
    # Acts 2-4: lined up against the main quest chains by position, one anchor per stretch (a ticked
    # step ticks the steps before it). The Trials of the Sekhemas and of Chaos get none: players run
    # them at different points, and a flag would skip what the guide puts before them. In Act 4 the
    # islands come in any order, so only Kingsmarch and the talks after a flagged boss have one.
    'act2.vastiri-outskirts.talk-to-zarka-uncut-skill-gem-lv5': ['MarakethMysticVastiriOutskirtsArduraCaravanUnlocked'],
    'act2.the-ardura-caravan.talk-to-hooded-one-sekhema-asala-2': ['CaravanMatriarchSeen'],
    'act2.the-ardura-caravan.enter-halani-gates': ['LockedGateSeen'],
    'act2.the-ardura-caravan.talk-to-sekhema-asala': ['AsalaClosedGatesChatSeen'],
    'act2.mawdun-mine.talk-to-risu-in-cage': ['DefectorTalkedToAtGates'],
    'act2.the-ardura-caravan.talk-to-risu-sekhema-asala': ['AsalaResponseAboutBurialSpiresSeen'],
    'act2.the-halani-gates.summon-asala-to-open-gates': ['G2_3FirstGateOpened'],
    'act2.the-ardura-caravan.talk-to-shambrin-zarka-sekhema-asala': ['AsalaA2HornOfVastiriQuestGiveSeen'],
    'act2.the-ardura-caravan.talk-to-zarka': ['MastodonTusksRewardSeen'],
    'act2.the-heart-of-keth.everburning-cinders': ['WaterGoddessBurned'],
    'act2.the-heart-of-keth.ignite-goddess-essence-of-water': ['EssenceOfTheWaterGodHeld'],
    'act2.the-ardura-caravan.talk-to-zarka-part-2': ['EssenceOfTheWaterGodRewardSeen'],
    'act2.valley-of-the-titans.find-3-ancient-seals-perimeter': ['TitanGrottoEntranceOpen'],
    'act2.the-ardura-caravan.talk-to-zarka-sekhema-asala': ['AncientGateKeyHeld'],
    'act2.the-ardura-caravan.sound-horn-at-top-of-caravan': ['SandstormHornUsed'],
    'act2.the-ardura-caravan.talk-to-sekhema-asala-part-3': ['MatriarchSpiresGossipSeen'],
    'act2.the-spires-of-deshar.speak-with-sekhema-asala-2': ['MatriarchGrantedArea_G2_12_1'],
    'act2.the-ardura-caravan.talk-hooded-one': ['HoodedOneA2Revealed'],
    'act2.the-ardura-caravan.talk-sekhema-asala': ['TravelledToAct3'],
    'act3.sandswept-marsh.talk-to-the-hooded-one': ['MetHoodedOneSandsweptMarsh'],
    'act3.ziggurat-encampment.talk-alva-oswald-the-hooded-one': ['MentorG3WaterLevelSeen'],
    'act3.the-venom-crypts-area.find-corpse': ['CrazySnakeLadyChestOpened'],
    'act3.the-venom-crypts-area.loot-orok-poison': ['CrazySnakeLadyPotionAcquired'],
    'act3.ziggurat-encampment.hand-orok-poison-to-servi-permanent-choice-artificer-s-orb': ['CrazySnakeLadyPotionDelivered'],
    'act3.infested-barrens.find-talk-alva-take-wp-near-her': ['AlvaG3TheSearchSeen'],
    'act3.jiquani-s-machinarium.summon-talk-alva': ['AlvaG3MachinariumSeen'],
    'act3.jiquani-s-machinarium.use-on-stone-altar-next-to-alva': ['UpperMachinariumDoorOpen'],
    'act3.jiquani-s-sanctum.summon-talk-alva': ['AlvaG3GeneratorsSeen'],
    'act3.jiquani-s-sanctum.loot-2-medium-soul-cores-place-in-generators': ['MachinariumAll3GeneratorsActive'],
    'act3.jiquani-s-sanctum.loot-core': ['VaalCrystalHeld'],
    'act3.jungle-ruins.use-the-large-soul-core-on-the-stone-altar': ['G3_2_2EntranceOpened'],
    'act3.the-matlan-waterways.walk-over-pressure-pads-6-8-per-layout-auto-activate-on-contact': ['WaterLevelLowered'],
    'act3.ziggurat-encampment.talk-alva': ['AlvaG3BarrierQuestSeen'],
    'act3.the-drowned-city.find-apex-of-filth': ['AggoratEntranceSeen'],
    'act3.the-drowned-city.find-the-molten-vault': ['TreasureVaultOswaldSummonAllySeen'],
    'act3.ziggurat-encampment.talk-to-oswald': ['TreasureVaultHamerDelivered'],
    'act3.apex-of-filth.loot-temple-door-idol': ['ZigguratDoorKeyHeld'],
    'act3.ziggurat-encampment.talk-alva-part-2': ['AlvaG3ZigguratDoorKeySeen'],
    'act3.ziggurat-encampment.door-behind-her': ['G3_12EntranceOpened'],
    'act3.temple-of-kopec.talk-alva-wait-for-lore': ['MakeTimePortalVisible'],
    'act3.ziggurat-encampment.take-the-gateway': ['TimePortalEntered'],
    'act3.ziggurat-encampment.talk-to-doryani': ['DoryaniGoToZigguratPresentSeen'],
    'act3.ziggurat-encampment.talk-doryani-again': ['DoryaniPresentRuinedUtzaalSeen'],
    'act3.ziggurat-encampment.alva-part-2': ['AlvaA3GoToAct4Unlock'],
    'act4.kingsmarch-hub.talk-to-doryani': ['KingsmarchDoryaniTheSearchSeen'],
    'act4.kingsmarch-hub.continue-to-town-talk-to-alva-with-rog': ['AlvaKingsmarchCharterGiveSeen'],
    'act4.kingsmarch-hub.accept-quest': ['A4DarkMistsQuestStarted'],
    'act4.kingsmarch-hub.talk-to-farrow': ['Met-Farrow'],
    'act4.kingsmarch-hub.talk-to-makoru-on-ship-choose-destination': ['MakoruSetSail'],
    'act4.singing-caverns.talk-to-hooded-one-tp-to-town': ['Act4SirenHoodedMentorSeenBefore'],
    'act4.kingsmarch-hideout.talk-to-ange': ['AngeOnSingingCavernsSeen'],
    'act4.kingsmarch-hideout.clear-hideout-talk-to-ange-hideout-trading': ['ThisIsMyHideout'],
    'act4.shrike-island-frag-matiki-map.kill-scourge-of-the-skies-fragment': ['G4_7ScourgeKilled'],
    'act4.shrike-island-frag-matiki-map.talk-to-hooded-one-tp-sail-next': ['Act4ShrikeIslandHoodedMentorSeenBefore'],
    'act4.solitary-confinement.talk-to-hooded-one-sail-to-isle-of-kin': ['Act4PrisonerHoodedMentorSeenBefore'],
    'act4.journey-s-end.talk-to-tujen': ['TujenJE_IntroSeen'],
    'act4.journey-s-end.dannig': ['Act4KalguuranVerisiumGiven'],
    'act4.journey-s-end.verisium-spikes': ['Act4DannigRuneSpikesHeld'],
    'act4.journey-s-end.freya': ['Act4FreyaSpokenToWithRuneSpikes'],
    'act4.journey-s-end.kill-omniphobia': ['Act4DeliriumEncounterComplete'],
    'act4.journey-s-end.talk-to-tujen-in-town-for-reward-2-skill-points': ['TujenA4DarkMistsCompleteSeen'],
    'act4.arastas.missionari-lorandis': ['TwilightOrderOnTheSpearSeen'],
    'act4.arastas.follow': ['TwilightOrderCommotionHeard'],
    'act4.arastas.destroy-shield': ['AratasAmbushComplete'],
    'act4.arastas.kill-torvian': ['ArastasGuardBossKilled'],
    'act4.heart-of-the-tribe.return-talk-to-hooded-one': ['Act4HoodedMentorOnTavakaiCured'],
    # The three tests go fire, nature, cold (QuestStates wants Kaom's and Maata's before Rakiata's).
    'act4.eye-of-hinekora.complete-3-tests-fire-nature-cold': ['EyeOfHinekoraRakiataTrialSuccess'],
    'act4.halls-of-the-dead.fight-yama-the-white-low-life-pool-easy-stun': ['HallsOfDeadYamaDefeated'],
    'act4.kingsmarch-hideout.shoreline-hideout': ['HideoutShorelineClaimableEntered'],
    'act4.plunder-s-point.give-4-maps-to-makoru': ['Act4TreasureMapsTurnedIn4'],
    'act4.plunder-s-point.sail': ['Visited-G4_13'],
    'act4.plunder-s-point.dannig': ['Act4DannigExpeditionTreasureIslandSeen'],
    'act4.plunder-s-point.expedition': ['Act4PlundersPointExpeditionComplete'],
    'act4.plunder-s-point.deserted-post': ['Act4PlundersPointExpeditionDungeonEntered'],
    'act4.plunder-s-point.summon-farrow': ['Act4ExpeditionDungeonFarrowSummoned'],
    'act1.grelwood.summon-and-speak-una': ['UnaTreeQuestGiveSeen'],
    'act1.clearfell-town.collect-runed-spikes': ['TreeOfSoulsRunesTakenFromRenly'],
    'act1.grelwood.activate-runic-seals': ['TreeOfSoulsMentorReleased'],
    'act1.grelwood.speak-una-after-seals': ['TreeOfSoulsReturnToUnaInClearfell'],
    'act1.clearfell-town.speak-una-after-seals': ['UnaHoodedOneInjuredGoToGrimTangle'],
    'act1.cemetery.speak-lachlann': ['BitterGuyQuestReceived'],
    'act1.cemetery.open-memorial-gate': ['GraveyardKeysUsed'],
    'act1.clearfell-town.speak-finn': ['CanopyQuestReceived'],
    'act1.clearfell-town.speak-una-for-quest': ['TreeOfSoulsQuestReceived'],
    'act1.ogham-village.collect-smithing-tools': ['CraftingBenchToolsHeld'],
    'act1.ogham-village.free-leitis': ['ExecutionerFemaleNPCReturnToClearfell'],
    'act1.riverbank.defeat-bloated-miller': ['MillerDefeated'],
    'act1.clearfell.defeat-beira': ['G1_2UrchinHagBossKilled'],
    'act1.mud-burrow.defeat-devourer': ['G1_3MudBurrowerHeadBossKilled', 'MudBurrowerQuestDefeatedMudBurrower'],
    'act1.grelwood.defeat-gerung': ['BrambleBossKilled'],
    'act1.grelwood.open-cauldron-hut': ['WitchCauldronLifeFlaskAcquired'],
    'act1.red-vale.activate-rust-obelisks': ['TreeOfSoulsRedValeAllRunesPickedUp'],
    'act1.red-vale.defeat-rust-king': ['G1_5TheRustKingBossKilled'],
    'act1.grim-tangle.defeat-ervig': ['GrimTangleBossKilled'],
    'act1.praetor-mausoleum.defeat-draven': ['G1_8HusbandMonsterKilled'],
    'act1.consort-tomb.defeat-asinia': ['G1_9WifeMonsterKilled'],
    'act1.cemetery.defeat-lachlann': ['G1_7_2BitterGuyBossKilled', 'BitterGuyDestroyed'],
    'act1.hunting-grounds.defeat-crowbell': ['G1_11CrowbellBossKilled'],
    'act1.freythorn.defeat-king-in-mists': ['CanopyQuestBossDefeated'],
    'act1.freythorn.cleanse-ominous-altars': ['OminousAltarsQuestRewardTaken'],
    'act1.ogham-farmlands.open-lute-box': ['UnaLuteQuestHaveLute', 'UnaLuteQuestDeliveredLute'],
    'act1.clearfell-town.give-lute-to-una': ['UnaSkillBookUsed'],
    'act2.deshar.find-loot-fallen-dekhara-near-tower-2-skill-points': ['SuicideNoteHeld', 'SuicideNoteDelivered'],
    'act2.the-ardura-caravan.give-final-letter-to-shambrin': ['FinalLetterSkillBookUsed'],
    'act1.ogham-village.defeat-executioner': ['G1_13_2ExecutionerBossKilled', 'ExecutionerSlain'],
    'act1.ogham-manor.defeat-geonor': ['IronCountKilled'],
    'act1.clearfell-town.collect-end-rewards': ['HoodedOneEndOfActGossipSeen'],
    'act1.clearfell-town.follow-beast-trail': ['HoodedOneEndOfActGossipSeen'],
    # Acts 2-4 and the Interludes: bosses by their area's kill flag, and quest items picked up or
    # used, matched by hand from QuestFlags (only where one flag clearly is that step).
    'act2.vastiri-outskirts.talk-to-the-hooded-one': ['Met-HoodedOneA2', 'HoodedOneDockA2Intro'],
    'act2.vastiri-outskirts.kill-rathbreaker':['G2_1RathbreakerBossKilled', 'RathbreakerDefeated'],
    'act2.mawdun-mine.kill-rudja-uncut-skill-gem-lv6': ['G2_10_2RudjaBossKilled', 'RudjaFoundryDefeated'],
    'act2.traitor-s-passage.opt-kill-balbala-the-traitor-djinn-barya-uncut-skill-gem-lv6': ['G2_2BalbalaKilled'],
    'act2.the-halani-gates.kill-jamanra-first-encounter': ['G2_3PerennialKingHumanBossKilled'],
    'act2.the-bone-pits.kill-hyenas-until-sun-clan-relic-drops': ['MedallionHyenaClanHeld'],
    'act2.the-bone-pits.kill-iktab-and-ekbab': ['G2_5_2MastodonBossKilled', 'MastodonTusksBossKilled'],
    'act2.the-bone-pits.loot-mastodon-tusks': ['MastodonTusksHeld'],
    'act2.keth.kill-snakes-until-kabala-clan-relic-drops': ['MedallionSerpentClanHeld'],
    'act2.keth.kill-kabala-constrictor-queen-the-venom-pit-2-skill-points': ['G2_4_1SerpentClanCasterBossKilled', 'G2_4_1KabalaSkillGemPickedUp'],
    'act2.the-heart-of-keth.kill-azarian': ['G2_4_3ForsakenSonKilled'],
    'act2.the-heart-of-keth.talk-water-goddess-halani': ['WaterGoddessPleaMade', 'WaterGoddessBurned'],
    'act2.valley-of-the-titans.find-medallion-relic-altar-place-both-relics-1-charm-slot-choose-buff': ['MedallionCombinedUsed', 'OneMedallionUsed'],
    'act2.the-titan-grotto.kill-zalmarath-the-colossus': ['G2_7TitanBossKilled', 'TitanQuestBossKilled'],
    'act2.the-titan-grotto.loot-flame-ruby': ['FlameRubyHeld'],
    'act2.the-well-of-souls.use-well-of-souls': ['WellOfSoulsUsed'],
    'act2.the-spires-of-deshar.kill-tor-gul': ['G2_9_2SkeletonSnakeBossKilled'],
    'act2.the-dreadnought.kill-jamanra-the-abomination-act-boss': ['PerennialKingFinalDefeated', 'G2_12_2PerennialKingBossKilled'],
    'act3.jungle-ruins.kill-mighty-silverfist-2-skill-points': ['G3_3QuadrillaBossKilled', 'G3_3SilverfistSkillGemPickedUp'],
    'act3.chimeral-wetlands.kill-xyclucian-the-chimera': ['ChimeralWetlandsBossDefeated', 'ChimeralWetlandBossDefeated'],
    'act3.jiquani-s-machinarium.loot-small-soul-core': ['SmallSoulCoreHeld'],
    'act3.jiquani-s-machinarium.kill-blackjaw-the-remnant': ['G3_6_1BlackJawKilled'],
    'act3.jiquani-s-sanctum.kill-zicoatl-warden-of-the-core': ['G3_6_2VaalStatueBossKilled'],
    'act3.azak-bog.kill-ignagduk-the-bog-witch': ['G3_7IgnagdukBogWitchKilled', 'BogWitchKilled'],
    'act3.the-molten-vault.1st-char-kill-mektul-the-forgemaster-reforging-bench-uncut-skill-gem-lv1': ['G3_9VaalForgeMasterKilled'],
    'act3.apex-of-filth.kill-queen-of-filth': ['G3_11QueenOfFilthKilled', 'QueenOfFilthDefeated'],
    'act3.temple-of-kopec.kill-ketzuli-high-priest-of-the-sun-upstairs': ['G3_12VaalSunWorshipperBossKilled'],
    'act3.utzaal.kill-viper-napuatzi': ['G3_14ViperNapuatziKilled', 'ViperNapuatziKilled'],
    'act3.the-black-chambers.kill-doryani-royal-thaumaturge-act-boss': ['DoryaniDefeated'],
    'act4.singing-caverns.kill-diamora-song-of-death-fragment': ['G4_3_2SirenBossKilled'],
    'act4.solitary-confinement.kill-the-prisoner-fragment': ['G4_5_2PrisonerBossKilled'],
    'act4.volcanic-warrens.kill-krutog-lord-of-kin-the-tyrant-throne': ['G4_1_2GoblinGiantBossKilled'],
    'act4.journey-s-end.kill-captain-harlin-loot-verisium': ['G4_2_2CaptainRothBossKilled'],
    'act4.whakapanu-island-frag-matiki-map.opt-shark-pit-great-white-one-shark-fin': ['Act4GreatWhiteOneDefeated', 'GreatWhiteOneDropHeld'],
    'act4.ngakanu.opt-give-shark-fin-to-kaimana': ['Act4MedicineWomanSharkFinTurnedIn', 'Act4MedicineWomanSharkFinTurnedIn2'],
    'act4.kingsmarch-hub.take-boat-charter-from-rog': ['BoatCharterHeld', 'BoatCharterUsed'],
    'act4.halls-of-the-dead.tawhoa-s-test-tattoo': ['Tattoo1UsedMaster'],
    'act4.halls-of-the-dead.tasalio-s-test-tattoo': ['Tattoo2UsedMaster'],
    'act4.halls-of-the-dead.ngamahu-s-test-tattoo': ['Tattoo3UsedMaster'],
    'act4.the-excavation.kill-benedictus-precursor-forge-talk-to-hooded-one': ['G4_10TwilightOverseerBossKilled'],
    'act4.heart-of-the-tribe.kill-tavakai-final-act-4-boss-talk-to-him': ['G4_11_2TavakaiKilled'],
    'interludes.interlude-5-3-mount-kriar-the-glad.slay-lythara-the-wayward-spear-40-spirit-spirit-gem-order-dependent-gemc': ['P3_2BossDefeated'],
    'interludes.interlude-5-3-mount-kriar-the-glad.slay-stormgore-the-guardian-lightning-reanimating-robots': ['P3_6BossDefeated'],
    'interludes.interlude-5-3-mount-kriar-the-glad.defeat-to-advance-the-fate-of-the-vaal-storyline': ['P3_7BossDefeated'],
    # The last step of each part and everything after the Interludes happen in town, so no area
    # entered further on passes them: the end-of-part talk, then Kingsmarch, Oriath and the Atlas.
    'interludes.interlude-5-1-ogham-the-refuge.complete-interlude-5-1-return-to-town': ['RenlyEndOfInterludePart1Seen'],
    'interludes.interlude-5-2-khari-bazaar.complete-interlude-5-2-return-to-town': ['AsalaEndOfInterludePart2Seen'],
    'interludes.completion-2-sp-final.after-all-3-interludes-talk-to-the-hooded-one-in-kingsmarch-2-skill-poin': ['Act4HoodedMentorOnInterludesCompleteSeen', 'Act4HoodedMentor_InterludeComplete'],
    'interludes.maps-endgame.travel-to-oriath': ['TravelledToOriath'],
    'interludes.maps-endgame.speak-to-farrow-then-the-hooded-one-found-lying-down-then-doryani': ['PlayerWokeUpEndGameHoodedOneCheckedOn', 'DoryaniEndgameOnWhatNow'],
    # shortcut: EndGameEnabled is taken to be set when the Atlas opens, from its name; if it turns
    # out to be set on reaching Oriath, use a first-map flag instead.
    'interludes.maps-endgame.endgame-atlas-maps-unlock-start-your-first-map-lvl-58-60-endgame-begins': ['EndGameEnabled', 'EndgameMapRewardTaken'],
}
# domistae/poe2-leveling commit 66eb88d ("reconcile guides to Forbidden Rites", 0.5.5) against the
# 90739c2 rows POE2Radar was built from. Runes of Aldur went core, so Farrow's Runeseeker quest is
# Act 4's alone; four rows that hid required progress behind one "(Opt)" are split; the Act 4 Torn
# Maps are required (they gate Plunder's Point). Ids are kept so saved progress still matches.
REMOVED_055 = {
    'act1.clearfell.speak-farrow', 'act1.hunting-grounds.collect-farrow-runestone',
    'act3.jungle-ruins.talk-to-farrow-at-the-start',
    'act3.jungle-ruins.runes-of-aldur-runeseeker-unlocks-unique-verisium-runeforging',
    'act3.jungle-ruins.opt-activate-the-jungle-ruins-runestone-runes-of-aldur',
    'act3.the-venom-crypts-area.opt-activate-the-venom-crypts-runestone-runes-of-aldur',
    'act3.azak-bog.talk-to-farrow-at-the-start', 'act3.azak-bog.runes-of-aldur-runeseeker',
    'act3.azak-bog.opt-activate-the-azak-bog-runestone-runes-of-aldur-3rd-of-3',
}
TORN_MAPS = [
    'act4.whakapanu-island-frag-matiki-map.opt-petrified-pirate-on-coast-torn-map-4-in-total',
    'act4.shrike-island-frag-matiki-map.opt-corpse-nest-impaled-karui-torn-map-4-in-total',
    'act4.isle-of-kin-matiki-map.opt-flayed-sailor-near-shore-torn-map-4-in-total',
    'act4.kedge-bay-map.opt-dead-man-s-chest-smuggler-s-stash-torn-map-4-in-total',
]
CHANGED_055 = {
    # Their books come from handing them in (ADDED_055), not from finding them.
    'act1.ogham-farmlands.open-lute-box': dict(rewards=[]),
    'act2.deshar.find-loot-fallen-dekhara-near-tower-2-skill-points': dict(
        text='Find the Fallen Dekhara at the foot of a tower and take the Final Letter.', rewards=[]),
    'act2.buried-shrines.enter-the-heart-of-keth': dict(text='Head for the shrine at the heart of the Buried Shrines.'),
    'act1.praetor-mausoleum.defeat-draven': dict(text="Kill Draven and take Draven's Memorial Key Piece."),
    'act1.consort-tomb.defeat-asinia': dict(text="Kill Asinia and take Asinia's Memorial Key Piece."),
    'act1.hunting-grounds.speak-delwyn': dict(text='(Opt) Talk to Delwyn: it only starts the wisp mechanic.', optional=True),
    'act1.hunting-grounds.complete-small-ritual': dict(
        text='Complete the small ritual away from the zone entrance: it spawns the locust trail to Freythorn.',
        optional=False),
    'act4.kingsmarch-hub.accept-quest-4-unlocks-13-ancient-runes-via-remnants': dict(
        text='Accept the Runeseeker quest', rewards=['Unlocks Verisium Anvil']),
    **{i: dict(optional=False) for i in TORN_MAPS},
    'act4.halls-of-the-dead.trial-of-ngakanu-3-tests-in-clover-leaf-loot-tattoos-choose-5-fire-cold': dict(
        text='Trial of Ngakanu: complete the three tests in the clover-leaf, each for a Blank Tattoo.', rewards=[]),
    'interludes.interlude-5-1-ogham-the-refuge.enter-scorched-farmlands-wp-the-blackwood-entrance-n-is-sealed-by-darkne': dict(
        text='Enter Scorched Farmlands (WP). The Blackwood entrance (N) is sealed by Darkness: clear it via Stones of Serle first.',
        optional=False, split=dict(suffix='opt-boss-duo-isolde-heldra', text='(Opt) Boss duo Isolde & Heldra (E)')),
    'interludes.interlude-5-2-khari-bazaar.sel-khari-sanctuary-wp-opt-two-wishes-place-yoon-s-barya-and-rangeen-s-b': dict(
        text='Enter Sel Khari Sanctuary and take the waypoint.', optional=False, rewards=[],
        split=dict(suffix='opt-two-wishes', rewards=['2x Rare Ring/Amulet/Jewel'],
                   text="(Opt) Two Wishes: place Yoon's Barya and Rangeen's Barya on their pedestals for 2 rare "
                        'jewelry picks (each a ring, amulet or jewel; the 2nd wish excludes the 1st category)')),
    'interludes.interlude-5-3-mount-kriar-the-glad.enter-the-cuachic-vault-maze-halls-opt-ancient-treasures-open-sealed-vau': dict(
        text='Enter The Cuachic Vault (maze halls).', optional=False, rewards=[],
        split=dict(suffix='opt-ancient-treasures', rewards=['Currency / loot'],
                   text='(Opt) Ancient Treasures: open Sealed Vaults at Stone Altars using Small Soul Cores found in the area')),
}


def tattoo_step(god, element, attribute):
    """One Halls of the Dead test: its tattoo is the resistance or the attribute (BaseItemTypes
    Tattoo<n>_2 and Tattoo<n>), so the resistance counts only once its own tattoo is used."""
    return dict(id=f'act4.halls-of-the-dead.{god.lower()}-s-test-tattoo', areaName='Halls of the Dead',
                text=f"{god}'s Test: turn in the Blank Tattoo at the Hinekora Totem and use the {element} Tattoo "
                     f'(+5% {element} Resistance) or the {attribute} Tattoo (+5 {attribute}).',
                optional=False, rewards=[f'+5% {element} Resistance'],
                target=dict(kind='NonSpatial', allowedAreaCodes=['G4_4_2']))


# Steps the route leaves out, each after the step it follows. The Well of Souls (WorldAreas
# Abyss_Intro, Abyss_Hub; quest AbyssTutorial) is a campaign quest of Act 2, not a league's.
# Kaimana (quest Act4RescueMedicineWoman) waits in Ngakanu once the Excavation is done and in
# Kingsmarch after the act. The three tattoo tests replace the one row that held them.
ADDED_055 = {
    # Una's quest, on offer in Clearfell Encampment once Renly has spoken (ours, not the route's).
    # Finn only chats then: his quest comes before Freythorn, where the route has it.
    'act1.clearfell-town.speak-renly-for-gem': [
        dict(id='act1.clearfell-town.speak-una-for-quest', areaName='Clearfell Encampment',
             text='Talk to Una for the Secrets in the Dark quest.', optional=False,
             target=dict(kind='Npc', label='Una', allowedAreaCodes=['G1_town'], metadataGlobs=['Metadata/npc/four_act1/una*'])),
    ],
    'act2.mastodon-badlands.opt-shrine-of-bones-effigy-near-checkpoint-support-gem-lv2': [
        dict(id='act2.mastodon-badlands.enter-lightless-passage', areaName='Mastodon Badlands',
             text='Follow the abyssal cracks in the ground into the Lightless Passage.', optional=False,
             target=dict(kind='AreaTransition', label='Lightless Passage', allowedAreaCodes=['G2_5_1'],
                         destinationAreaCode='Abyss_Intro')),
        dict(id='act2.the-well-of-souls.use-well-of-souls', areaName='The Well of Souls',
             text='Use the Well of Souls: it reveals Desecrated modifiers, the ones the bones abyssal '
                  'monsters drop (a Jawbone, for one) add to gear. Then back to Mastodon Badlands.',
             optional=False, target=dict(kind='NonSpatial', allowedAreaCodes=['Abyss_Hub'])),
    ],
    'act4.halls-of-the-dead.trial-of-ngakanu-3-tests-in-clover-leaf-loot-tattoos-choose-5-fire-cold': [
        tattoo_step('Tawhoa', 'Lightning', 'Dexterity'),
        tattoo_step('Tasalio', 'Cold', 'Intelligence'),
        tattoo_step('Ngamahu', 'Fire', 'Strength'),
    ],
    # Rog hands over the charter Makoru's ship needs (QuestStates: "Take the Boat Charter from Rog").
    'act4.kingsmarch-hub.continue-to-town-talk-to-alva-with-rog': [
        dict(id='act4.kingsmarch-hub.take-boat-charter-from-rog', areaName='Kingsmarch',
             text='Take the Boat Charter from Rog.', optional=False,
             target=dict(kind='Npc', label='Rog', allowedAreaCodes=['G4_town'],
                         metadataGlobs=['Metadata/NPC/League/Expedition/Dealer'])),
    ],
    # Two rewards the route counts where their item is found: the quest (UnasLute, the final letter's) gives
    # its Book of Specialisation for handing it in. Side steps, so that handing one in early does not
    # pass the route up to here.
    'act1.ogham-manor.return-town': [
        dict(id='act1.clearfell-town.give-lute-to-una', areaName='Clearfell Encampment',
             text='Give Una her lute, then use the Book of Specialisation she gives you.', optional=True,
             rewards=['+2 Weapon Set Skill Points'],
             target=dict(kind='Npc', label='Una', allowedAreaCodes=['G1_town'], metadataGlobs=['Metadata/npc/four_act1/una*'])),
    ],
    'act2.the-spires-of-deshar.tp-back-to-town': [
        dict(id='act2.the-ardura-caravan.give-final-letter-to-shambrin', areaName='The Ardura Caravan',
             text='Give Shambrin the Final Letter from Deshar, then use the Book of Specialisation she gives you.',
             optional=True, rewards=['+2 Weapon Set Skill Points'],
             target=dict(kind='Npc', label='Shambrin', allowedAreaCodes=['G2_town'],
                         metadataGlobs=['Metadata/NPC/Four_Act2/MarakethTrader'])),
    ],
    # Kaimana is in the first Ngakanu (G4_11_1a), which the route never visits, and in Kingsmarch
    # once she is back from the second.
    'act4.heart-of-the-tribe.return-talk-to-hooded-one': [
        dict(id='act4.ngakanu.opt-give-shark-fin-to-kaimana', areaName='Kingsmarch',
             text="(Opt) Once Kaimana is back in Kingsmarch, give her the Great White One's Shark Fin.",
             optional=True, rewards=["Kaom's Lesson or Rakiata's Lesson"],
             target=dict(kind='Npc', label='Kaimana', allowedAreaCodes=['G4_town'],
                         metadataGlobs=['Metadata/NPC/Four_Act4/KaruiMedicineWomanKingsmarch'])),
    ],
}


# The route's areas where 1.0 has two of the same name, or none: the route's Arastas and Ngakanu are
# the second ones (G4_8b after the weapon pieces, G4_11_1b after the Excavation; the first are
# early visits it skips), and Azarian and the Water Goddess are in Buried Shrines, at its heart.
AREAS_10 = {'act2.the-heart-of-keth.': ('G2_4_1', 'G2_4_3'), 'act4.arastas.': ('G4_8a', 'G4_8b'),
            'act4.ngakanu.': ('G4_11_1a', 'G4_11_1b'), 'act4.the-excavation.sail-to-ngakanu': ('G4_11_1a', 'G4_11_1b')}
TARGETS_10 = {
    'act2.buried-shrines.enter-the-heart-of-keth': dict(kind='NonSpatial', label='Campaign instruction',
                                                        allowedAreaCodes=['G2_4_3'], destinationAreaCode=''),
    # The route names the zone before it.
    'act2.path-of-mourning.enter-the-spires-of-deshar': dict(kind='AreaTransition', label='The Spires of Deshar',
                                                             allowedAreaCodes=['G2_9_1'], destinationAreaCode='G2_9_2'),
    'act2.deshar.find-loot-fallen-dekhara-near-tower-2-skill-points': dict(
        kind='QuestObject', label='Fallen Dekhara', metadataGlobs=['Metadata/Chests/SpireCorpseChest']),
    'act4.arastas.enter-excavation': dict(kind='AreaTransition', label='The Excavation', allowedAreaCodes=['G4_8b'],
                                          destinationAreaCode='G4_10'),
}


def fix_areas_10(o):
    t = o.setdefault('target', {})
    if o['id'] in TARGETS_10:
        t.update(TARGETS_10[o['id']])
    for prefix, (old, new) in AREAS_10.items():
        if o['id'].startswith(prefix):
            t['allowedAreaCodes'] = [new if c == old else c for c in t.get('allowedAreaCodes') or [new]]
            if t.get('destinationAreaCode') == old:
                t['destinationAreaCode'] = new
    return o


def split_area(o):
    """Where a split-off optional step is done: inside the area its row enters, else the row's own."""
    t = o.get('target') or {}
    return [t['destinationAreaCode']] if t.get('destinationAreaCode') else t.get('allowedAreaCodes')


def apply_055(objectives):
    """The objectives brought up to the 0.5.5 route (see CHANGED_055, ADDED_055)."""
    out = []
    for o in objectives:
        if o['id'] in REMOVED_055:
            continue
        change = CHANGED_055.get(o['id'])
        if not change:
            out.append(o)
            continue
        o = json.loads(json.dumps(o))
        for key in ('text', 'optional', 'rewards'):
            if key in change:
                o[key] = change[key]
        if 'text' in change:
            o.setdefault('target', {})['guidance'] = change['text']
        elif change.get('optional') is False:
            o['text'] = re.sub(r'^\(Opt\)\s*', '', o['text'])
        out.append(o)
        if 'split' in change:  # the optional half of a row that also held a required step
            sp = change['split']
            out.append(dict(id=o['id'][:o['id'].rfind('.') + 1] + sp['suffix'], areaName=o['areaName'],
                            branch=o.get('branch'), text=sp['text'], optional=True, rewards=sp.get('rewards', []),
                            target=dict(kind='NonSpatial', allowedAreaCodes=split_area(o), guidance=sp['text'])))
    out = [fix_areas_10(step) for o in out for step in [o] + ADDED_055.get(o['id'], [])]
    missing = (REMOVED_055 | set(CHANGED_055) | set(ADDED_055)) - {o['id'] for o in objectives}
    return out, missing


class CuePage(html.parser.HTMLParser):
    """The visual cues of a domistae act page, by the zone header above them."""
    def __init__(self):
        super().__init__(convert_charrefs=True)
        self.cues, self.zone, self.mode, self.depth, self.buf, self.skip = {}, '', None, 0, [], 0

    def handle_starttag(self, tag, attrs):
        cls = (dict(attrs).get('class') or '').split()
        if self.mode:
            self.depth += 1
            self.skip += tag in ('button', 'svg') or 'lvl' in cls or 'wp' in cls
        elif 'zone-header' in cls:
            self.mode, self.depth, self.buf = 'zone', 1, []
        elif 'note' in cls and 'cue' in cls:
            self.mode, self.depth, self.buf = 'cue', 1, []

    def handle_endtag(self, tag):
        if not self.mode:
            return
        if self.skip and tag in ('button', 'svg', 'span'):
            self.skip -= 1
        self.depth -= 1
        if self.depth == 0:
            text = ' '.join(''.join(self.buf).split())
            if self.mode == 'zone':
                self.zone = text
            else:
                self.cues.setdefault(self.zone, []).append(re.sub(r'^Visual cue\s*', '', text, flags=re.I))
            self.mode = None

    def handle_data(self, d):
        if self.mode and not self.skip:
            self.buf.append(d)


# Entity paths the route gives that match nothing in the game's tables (NPCs, MonsterVarieties,
# Chests), so the guide never found them: the paths those tables have. The Riverbank's Large
# Chests are its three tutorial chests ("*large*" matched 56 others and none of them).
GLOB_FIXES = {
    'act1.riverbank.speak-wounded-man': 'Metadata/Terrain/Gallows/Act1/1_1/Objects/TutorialNPCZombie',
    'act1.riverbank.loot-large-chests': 'Metadata/Chests/GallowsTutorialChest*|Metadata/Chests/TutorialSupportGemChest',
    'act1.ogham-farmlands.defeat-crop-circle-dogs': 'Metadata/Monsters/RabidFeralDogMonster/RabidDogLargeFarmlands',
    # The route names other bosses here: Anundr, the Sandworm; Jamanra; Ekbab. A leading '*' makes
    # the glob the whole path, so a minion of the boss (MudBurrowerHeadBossMinion1) neither leads
    # the path nor ticks the step when it dies.
    'act1.mud-burrow.defeat-devourer': '*Metadata/Monsters/MudBurrower/MudBurrowerHeadBoss'
                                       '|*Metadata/Monsters/MudBurrower/MudBurrowerHeadBossCampaignSTANDALONE',
    'act1.freythorn.defeat-king-in-mists': '*Metadata/Monsters/VoodooKing/VoodooKingBoss2'
                                           '|*Metadata/Monsters/VoodooKing/VoodooKingBoss3',
    # No table has the Red Vale's Obelisks of Rust: the landmark list's path for them (acts.json,
    # from chicky's Radar). Each opens like a chest, so the path moves on to the next one.
    'act1.red-vale.activate-rust-obelisks': 'Metadata/Terrain/Gallows/Act1/1_5/Objects/QuestChestBase',
    'act3.jungle-ruins.kill-mighty-silverfist-2-skill-points': '*Metadata/Monsters/Quadrilla/QuadrillaBoss'
                                                               '|*Metadata/Monsters/Quadrilla/QuadrillaBossCampaignSTANDALONE',
}

# Words of a boss step's label that say nothing about which boss it is.
BOSS_LABEL_NOISE = {'the', 'of', 'and', 'an', 'in', 'to', 'first', 'encounter', 'act', 'boss', 'skill', 'gem',
                    'points', 'talk', 'him', 'loot', 'kill', 'defeat', 'uncut', 'rare', 'final'}


def area_boss_globs(area, label, area_bosses, monsters):
    """A boss step the route gives no entity for: the area's own boss (WorldAreas.Bosses) whose
    name shares the most words with the step's label, as whole-path globs (without the trailing
    '_' that tell MonsterVarieties rows apart, which the match drops from the path too). None for a step like
    "Kill hyenas until the Sun Clan Relic drops", which is about the monsters, not the boss."""
    if re.search(r'\buntil\b', label, re.I):
        return ''
    words = lambda s: {w for w in re.findall(r'[a-z]+', s.lower().replace("'s", '')) if len(w) > 2} - BOSS_LABEL_NOISE
    want = words(label)
    scored = [(len(want & words(monsters[k]['Name'])), monsters[k]['Id']) for k in area_bosses.get(area, [])]
    best = max((n for n, _ in scored), default=0)
    return '|'.join(f'*{i.rstrip("_")}' for n, i in scored if best and n == best)

# The QuestFlags row set when a step's permanent reward is taken (the book used, the trial's
# points granted, the tattoo chosen). With the quest log readable, the Permanent rewards card counts
# these instead of the steps passed. Only flags whose name and step match beyond doubt; the rest
# stay counted by step.
REWARD_FLAGS = {
    'act1.hunting-grounds.defeat-crowbell': 'CrowbellSkillBookUsed',
    'act1.clearfell-town.give-lute-to-una': 'UnaSkillBookUsed',
    'act2.keth.kill-kabala-constrictor-queen-the-venom-pit-2-skill-points': 'G2_4_1KabalaSkillGemPickedUp',
    'act2.the-ardura-caravan.give-final-letter-to-shambrin': 'FinalLetterSkillBookUsed',
    'act2.trial-of-the-sekhemas.1st-ascendancy': 'AscendancyPoints1',
    'act3.jungle-ruins.kill-mighty-silverfist-2-skill-points': 'QuadrillaBossSkillBookUsed',
    'act3.chimeral-wetlands.return-2nd-ascendancy': 'AscendancyPoints2',
    'act3.trial-of-chaos.2nd-ascendancy': 'AscendancyPoints2',
    # Aggorat's heart, and Act 4's Mist-shrouded Tome (Tujen) and Tattoo of Hinekora: the flags
    # QuestStaticRewards gives the two weapon set points on.
    'act3.aggorat.stab-with-dagger-2-skill-points': 'SacrificialHeartDestroyed',
    'act4.journey-s-end.talk-to-tujen-in-town-for-reward-2-skill-points': 'A4BlindBeastSkillBookUsed',
    'act4.trial-of-the-ancestors.talk-to-navali-and-hinekora-2-skill-points': 'A4Tattoo4Used',
    'act4.halls-of-the-dead.tawhoa-s-test-tattoo': 'Tattoo1_2Used',
    'act4.halls-of-the-dead.tasalio-s-test-tattoo': 'Tattoo2_2Used',
    'act4.halls-of-the-dead.ngamahu-s-test-tattoo': 'Tattoo3_2Used',
    'interludes.interlude-5-3-mount-kriar-the-glad.book-of-specialization-2-skill-points': 'IceTusksSkillBookUsed',
    'interludes.completion-2-sp-final.after-all-3-interludes-talk-to-the-hooded-one-in-kingsmarch-2-skill-poin': 'InterludeFinalSkillBookUsed',
}

# The QuestFlags row set when a step's permanent reward is given up for the other choice (the
# attribute tattoo used instead of the resistance one, BaseItemTypes Tattoo<n>). The reward then
# no longer counts as one to get.
MISSED_FLAGS = {
    'act4.halls-of-the-dead.tawhoa-s-test-tattoo': 'Tattoo1Used',
    'act4.halls-of-the-dead.tasalio-s-test-tattoo': 'Tattoo2Used',
    'act4.halls-of-the-dead.ngamahu-s-test-tattoo': 'Tattoo3Used',
}

# Permanent rewards 1.0 grants as bonus passives (PassiveSkillQuestStaticRewards), by step: the
# route's text for it and the passives, by the flag their id ends in (QuestFlagRewardPassive<flag>;
# several: a choice). Their text, and for one passive the flag it is granted by, come from the game,
# so a patch that changes one changes the guide.
BONUS_REWARDS = {
    'act1.clearfell.defeat-beira': ('+10% Cold Resistance', ['CroneDropUsed']),
    'act1.freythorn.defeat-king-in-mists': ('+30 Spirit', ['SpiritDraught1Used']),
    'act1.ogham-manor.defeat-candlemass': ('+20 Maximum Life', ['ManorGargoyleUsed']),
    'act2.valley-of-the-titans.find-medallion-relic-altar-place-both-relics-1-charm-slot-choose-buff':
        ('+1 Charm Slot + choose buff', ['MedallionSerpentActive', 'MedallionHyenaActive']),
    'act2.the-spires-of-deshar.interact-with-sisters-of-garukhan-shrine-10-lightning-res':
        ('+10% Lightning Res', ['KinarhaShrineActivated']),
    'act3.ziggurat-encampment.hand-orok-poison-to-servi-permanent-choice-artificer-s-orb':
        ('PERMANENT CHOICE', ['SnakeLadyPotionUsed1', 'SnakeLadyPotionUsed2', 'SnakeLadyPotionUsed3']),
    'act3.jiquani-s-machinarium.use-flame-core-10-fire-res': ('+10% Fire Res', ['SoulCoreConsumableUsed']),
    'act3.azak-bog.use-gemrot-skull-30-spirit-uncut-spirit-gem-lv10': ('+30 Spirit', ['SpiritDraught2Used']),
    'act4.ngakanu.opt-give-shark-fin-to-kaimana': ("Kaom's Lesson or Rakiata's Lesson", ['Act4KaomTotemUsed', 'Act4RakiataTotemUsed']),
    'act4.eye-of-hinekora.silent-hall-altar-pay-respects-talk-to-navali-5-max-mana': ('+5% Max Mana', ['NavaliCorpseActivated']),
    'act4.halls-of-the-dead.tawhoa-s-test-tattoo': ('+5% Lightning Resistance', ['Tattoo1_2Used']),
    'act4.halls-of-the-dead.tasalio-s-test-tattoo': ('+5% Cold Resistance', ['Tattoo2_2Used']),
    'act4.halls-of-the-dead.ngamahu-s-test-tattoo': ('+5% Fire Resistance', ['Tattoo3_2Used']),
    'act4.abandoned-prison-frag-matiki.open-chapel-kill-forael-use-goddess-of-justice-flask-choice':
        ('Flask choice', ['JusticeScaleActive1', 'JusticeScaleActive2']),
    'act5.act5waterwheel.drink-the-mysterious-vial': ('+5% Maximum Life', ['WaterWheelVial-TitansHeadUsed']),
    'act5.act5blightedgraveyard.consume-the-gemcrust-skull': ('+40 Spirit', ['GemcrustSkullUsed']),
}

# The bonus passives' stats as the reward text words them ("+N" and "N%" filled in).
STAT_TEXT = {
    'base_cold_damage_resistance_%': '+{}% Cold Resistance',
    'base_fire_damage_resistance_%': '+{}% Fire Resistance',
    'base_lightning_damage_resistance_%': '+{}% Lightning Resistance',
    'base_spirit': '+{} Spirit',
    'base_maximum_life': '+{} Maximum Life',
    'maximum_life_+%': '+{}% Maximum Life',
    'maximum_mana_+%': '+{}% Maximum Mana',
    'num_charm_slots': '+{} Charm Slot',
    'charm_charges_gained_+%': '+{}% Charm Charges Gained',
    'charm_duration_+%': '+{}% Charm Duration',
    'stun_threshold_+%': '+{}% Stun Threshold',
    'ailment_threshold_+%': '+{}% Ailment Threshold',
    'mana_regeneration_rate_+%': '+{}% Mana Regeneration Rate',
    'global_armour_evasion_energy_shield_+%': '+{}% Global Defences',
    'armour_%_applies_to_fire_cold_lightning_damage': '{}% of Armour applies to Elemental Damage',
    'base_deflection_rating_%_of_evasion_rating': '{}% of Evasion Rating as Deflection',
    'energy_shield_delay_-%': '{}% faster start of Energy Shield Recharge',
    'flask_life_to_recover_+%': '+{}% Life Flask Recovery',
    'flask_mana_to_recover_+%': '+{}% Mana Flask Recovery',
    'additional_dexterity': '+{} Dexterity',
    'additional_intelligence': '+{} Intelligence',
    'additional_strength': '+{} Strength',
}


def bonus_passives(csvdir):
    """The campaign's bonus passives by the flag their id ends in: (name, [stat text])."""
    rows = lambda name: list(csv.DictReader(open(f'{csvdir}/{name}.csv', encoding='utf-8')))
    nums = lambda v: [int(x) for x in re.findall(r'\d+', v or '')]
    stats = [r['Id'] for r in rows('Stats')]
    passives = rows('PassiveSkills')
    out = {}
    for r in rows('PassiveSkillQuestStaticRewards'):
        if not r['string_32'].startswith('Unlocked in Act'):
            continue
        p = passives[int(r['PassiveSkill1'])]
        ids = nums(p['Stats'])
        if not ids:  # the heading of a choice ("Venom Draught")
            continue
        texts = []
        for n, i in enumerate(ids):
            assert stats[i] in STAT_TEXT, f'no wording for the bonus passive stat {stats[i]} ({p["Name"]})'
            texts.append(STAT_TEXT[stats[i]].format(p[f'Stat{n + 1}Value']))
        out[p['Id'][len('QuestFlagRewardPassive'):].rstrip('_')] = (p['Name'], texts)
    return out


def bonus_hints(csvdir):
    """Where the game says each bonus passive's item is found ("Find Beira in Clearfell"), by flag."""
    passives = list(csv.DictReader(open(f'{csvdir}/PassiveSkills.csv', encoding='utf-8')))
    return {passives[int(r['PassiveSkill1'])]['Id'][len('QuestFlagRewardPassive'):].rstrip('_'): r['string_56']
            for r in csv.DictReader(open(f'{csvdir}/PassiveSkillQuestStaticRewards.csv', encoding='utf-8'))}


def bonus_text(passives, flags):
    """One reward, or a choice of them ("A (+x) or B (+y)"), with what every option gives apart."""
    options = [passives[f] for f in flags]
    common = [t for t in options[0][1] if all(t in o[1] for o in options)]
    if len(options) == 1:
        return common
    named = len({name for name, _ in options}) == len(options)
    choice = [' and '.join(t for t in texts if t not in common) for _, texts in options]
    choice = [f'{name} ({c})' if named else c for (name, _), c in zip(options, choice)]
    return common + [' or '.join(choice)]


# Who the side quests send you to in the campaign's towns (data/CampaignErrands.h).
TOWN_NPCS = ['Renly', 'Una', 'Finn', 'Shambrin', 'Zarka', 'Servi', 'Oswald', 'Kaimana', 'Makoru', 'Dannig', 'Tujen',
             'Farrow', 'Varric', 'Elwynian', 'Cedrus']


KINDS = {None: 'None', 'Npc': 'Npc', 'QuestObject': 'QuestObject', 'Boss': 'Boss',
         'AreaTransition': 'AreaTransition', 'WaypointIcon': 'Waypoint', 'NonSpatial': 'NonSpatial',
         'Place': 'Place'}


# The game font draws Latin-1 only: typographic marks outside it become their plain forms.
PLAIN = {'\u2014': ' - ', '\u2013': '-', '\u2248': '~', '\u2192': '->', '\u201c': '"', '\u201d': '"',
         '\u2018': "'", '\u2019': "'", '\u2026': '...'}


def plain(s):
    for mark, text in PLAIN.items():
        s = s.replace(mark, text)
    return re.sub(r' {2,}', ' ', s)


def cstr(s):
    out = []
    for b in plain(s or '').encode('utf-8'):
        c = chr(b)
        if c == '\\':
            out.append('\\\\')
        elif c == '"':
            out.append('\\"')
        elif 32 <= b < 127:
            out.append(c)
        else:
            out.append('\\%03o' % b)
    return '"' + ''.join(out) + '"'


def fix(s):
    """The source text is UTF-8 read as cp1252 (â€” for an em dash), some of it twice: undo that."""
    s = s or ''
    for _ in range(3):
        if not any(c in s for c in '\u00e2\u00c3\u00c2'):
            break
        try:  # bytes cp1252 leaves undefined (0x81, 0x8d, 0x8f, 0x90, 0x9d) went through as themselves
            raw = b''.join(c.encode('cp1252') if c not in '\x81\x8d\x8f\x90\x9d' else c.encode('latin-1') for c in s)
            s = raw.decode('utf-8')
        except (UnicodeEncodeError, UnicodeDecodeError):
            break
    return s


def norm(name):
    name = fix(name).lower()
    name = re.sub(r'\(.*?\)|\binterlude \d\.\d\b|[^a-z\' ]', ' ', name)
    name = re.sub(r'\b(map|hub|frag|matiki|area|the)\b', ' ', name)
    return ' '.join(name.split())


# Acts the route data does not cover yet, built from the game's own quest objectives: chapter ->
# Quest.Act. Before 1.0 the export's act 6 is the Interludes, which have a route of their own.
QUEST_ROUTE_ACTS = {5: '5', 6: '6'}


def slug(text):
    return re.sub(r'[^a-z0-9]+', '-', text.lower()).strip('-')[:80]


def campaign_quests(csvdir):
    return [q for q in csv.DictReader(open(f'{csvdir}/Quest.csv', encoding='utf-8')) if q['Type'] in ('0', '1')
            and not q['Id'].startswith('Interlude') and 'League' not in q['Id'] and not q['Id'].startswith('Conquerors')]


def release_campaign(csvdir):
    """Whether the export is from 1.0 on, which has Acts 5-6 and no Interludes. An export without
    Act 6 quests predates it: its Act 5 quests ("The Siege of Oriath") are the Interludes' ending."""
    return any(q['Act'] == '6' for q in campaign_quests(csvdir))


# Steps 1.0 takes away with the Interludes.
DROPPED_10 = {'act4.heart-of-the-tribe.unlocks-interludes'}


# Permanent rewards on quest-built steps, by (quest, objective): the reward and the flag that says it
# was taken. The four books are the Interludes' (the same flag rows). The Vial's and the Skull's text
# comes from their bonus passives (BONUS_REWARDS).
QUEST_REWARDS = {
    ('Act5WaterWheel', 'Drink the Mysterious Vial'): ('+5% Maximum Life', 'WaterWheelVial-TitansHeadUsed'),
    ('Act5BlightedGraveyard', 'Consume the Gemcrust Skull'): ('+40 Spirit', 'GemcrustSkullUsed'),
    ('Act5TrarthanGladiator', 'Use the Book of Specialisation'): ('+2 Skill Points', 'CyclopsBoss-InterludePart1SkillBookUsed'),
    ('Act5DenOfPleasure', 'Use the Book of Specialisation'): ('+2 Skill Points', 'DwarvenPipeBoss-InterludePart2SkillBookUsed'),
    ('A6Beast', 'Defeat Oriana, the Fractured'): ('+2 Skill Points', 'Oriana-InterludePart3SkillBookUsed'),
    # What Elwynian hands over (QuestRewardOffers Act5IceCistern, Act5BlightedCore).
    ('Act5WaterWheel', 'Take the Reward from Elwynian'): ('Mysterious Vial', None),
    ('Act5BlightedGraveyard', 'Take a Reward from Elwynian'): ('Skill Gem Lv14', None),
}

# What the objectives leave out, by step id: (label, reward, how to), None keeps what is there.
QUEST_EXTRAS = {
    'act5.act5undercroftrafe.locate-the-forbidden-treasure-in-the-cisterns':
        ("Rafe's Stash", 'Spirit Gem Lv13', 'A hidden wall switch near the Cisterns waypoint opens it. If it does nothing, follow '
                                            "Rafe's other leads first."),
    'act5.act5undercroftrafe.find-the-deranged-man': ('Makeshift Prison', None, 'Free Rafe from the cell and hear him out.'),
    'act6.a6beast.defeat-oriana-the-fractured':
        (None, None, 'The Book of Specialisation drops after her speech, not when she dies. Right-click it.'),
}

# Where the main objectives of Acts 5-6 that name no one and nothing to enter are, by step id after
# "act<n>.<quest>.": the landmark (acts.json) the way there leads to, as firerister-ops/PoE2Quest
# pairs them (CampaignTracker.cs, MIT). The rest ("Follow Cedrus") lead on to the next step's place
# (CampaignGuide.h PlaceStep). {step: (landmark, entity globs)}
PLACES = {
    'act5.act5siegeoforiath.travel-inland': ('Cedrus', ''),
    'act5.act5siegeoforiath.reach-the-city-walls': ('Cedrus', ''),
    'act5.act5siegeoforiath.free-the-stranded-man': ('Cedrus', ''),
    'act5.act5siegeoforiath.reach-cedrus-hideaway': ('Odyg, the Watch Sergeant', ''),
    'act5.act5siegeoforiath.reach-cedrus-hideaway-again': ('The Hideaway', ''),
    'act5.act5siegeoforiath.find-the-entrance-to-the-cisterns': ('The Cisterns', ''),
    'act5.act5siegeoforiath.find-the-entrance-to-the-plaza-of-patrons': ('The Vermin Lord', ''),
    'act5.act5siegeoforiath.find-the-entrance-to-the-plaza-of-patrons-again': ('Plaza of Patrons', ''),
    'act5.act5siegeoforiath.find-the-entrance-to-the-eternal-pantheon': ('Eternal Pantheon', ''),
    'act5.act5siegeoforiath.find-the-temple-of-innocence': ('Temple of Innocence', ''),
    'act5.act5siegeoforiath.summon-cedrus-and-hooded-one': ('Temple of Innocence', ''),
    'act5.act5siegeoforiath.follow-cedrus-and-hooded-one': ('Temple of Innocence', ''),
    'act5.act5siegeoforiath.find-the-entrance-to-the-gardens-of-cecilia': ('Gardens of Cecilia', ''),
    'act5.act5siegeoforiath.find-the-entrance-to-the-fallen-estates': ('Fallen Estates', ''),
    'act5.act5siegeoforiath.reach-the-gate': ('The Gate', ''),
    'act5.act5siegeoforiath.summon-cedrus-and-elwynian': ('The Gate', ''),
    'act5.act5siegeoforiath.reach-the-high-templar-s-estate': ('Estate of the High Templar', ''),
    # No landmark: the busts are in other rooms each time, two a floor, and show up once near.
    'act5.act5siegeoforiath.search-the-estate-for-busts': ('', 'KeyBustDispenser'),
    'act5.act5siegeoforiath.meet-elwynian-in-the-dining-room': ('Siro, the Tortured Beast', ''),
    'act5.act5siegeoforiath.place-the-busts-on-the-plinths': ('Siro, the Tortured Beast', ''),
    'act5.act5siegeoforiath.explore-the-undercroft-for-an-exit': ('Cradle of the Nine', ''),
    'act5.act5siegeoforiath.explore-the-cradle-of-the-nine': ('Boss entrance', ''),
    'act5.act5siegeoforiath.summon-cedrus': ('Boss entrance', ''),
    'act5.act5siegeoforiath.explore-the-cradle-of-the-nine-again': ('Boss entrance', ''),
    'act5.act5siegeoforiath.reach-the-sarcophagus': ('Paulius, Protector of the Nine', 'CradleSarcophagus'),
    'act5.act5siegeoforiath.investigate-the-ancient-sarcophagus': ('Paulius, Protector of the Nine', 'CradleSarcophagus'),
    'act5.act5siegeoforiath.explore-the-procession-hall': ('Nero, Pontifex of Utopia', ''),
    'act5.act5siegeoforiath.explore-the-procession-hall-again': ('Noble Terraces', ''),
    'act5.act5siegeoforiath.find-the-sea-gate': ('The Sea Gate', ''),
    'act5.act5siegeoforiath.witness-lumerius-speech': ('The Sea Gate', ''),
    'act5.act5siegeoforiath.open-the-sea-gate': ('The Sea Gate', ''),
    'act5.act5siegeoforiath.reach-the-beast': ('Lumerius, the Saviour', ''),
    'act6.a6asala.find-a-way-to-free-asala': ('Asala, the Divine Sekhema', ''),
    'act6.a6asala.open-the-cocoon': ('Return to Corrupted Expanse', ''),
    'act6.a6doryani.find-a-way-to-free-doryani': ('Doryani, the Prodigium', ''),
    'act6.a6doryani.open-the-cocoon': ('Return to Corrupted Expanse', ''),
    'act6.a6tavakai.find-a-way-to-free-tavakai': ('Tavakai, the Ngakuramakoi', ''),
    'act6.a6tavakai.open-the-cocoon': ('Return to Corrupted Expanse', ''),
    'act6.a6asala.explore-asala-s-dream': ('Asala, the Divine Sekhema', 'HoodedMentorCocoon'),
    'act6.a6doryani.explore-doryani-s-dream': ('Doryani, the Prodigium', 'HoodedMentorCocoon'),
    'act6.a6tavakai.explore-tavakai-s-dream': ('Tavakai, the Ngakuramakoi', 'HoodedMentorCocoon'),
    'act6.a6beast.find-oriana': ('Oriana, the Fractured', ''),
    'act6.a6beast.listen-to-oriana': ('Oriana, the Fractured', ''),
    'act6.a6beast.locate-the-beast': ('Nexus of Nightmare', ''),
    'act6.a6beast.locate-the-beast-again': ('The Beast (Phase 1)', ''),
}

# The optional places of Acts 5-6, which no quest objective names: rewards and what to do from
# domistae's 1.0 act pages, names and minimap icons from the game (Sikaka/POE2Radar's
# CampaignPoiData.json), flags from QuestFlags. (area, the main or quest step it goes before,
# landmark name, what to do, reward, how to, flags that mark it done.) A place whose loot is random
# has no reward, so only the "everything" detail walks to it.
#
# Not here: the Blind Beast's Sulphite Potion (Act 4), which exilecompass lists as +10% Lightning
# Resistance. In 1.0 its quest (Act4KillGoblinBeast) has no states and the potion's flag no reward
# in QuestStaticRewards or PassiveSkillQuestStaticRewards.
LOOT_STEPS = [
    ('G5_1', 'Defeat Odyg, the Watch Sergeant', 'Naval Boatshed', "Kill Admiral Korvan in the Naval Boatshed for the Festering Seafarer's Key",
     'Key for The Fair Marylene', '', ['Act5HarbourCannoneerDefeated']),
    ('G5_1', 'Defeat Odyg, the Watch Sergeant', 'The Fair Marylene', 'Open the Locked Trunk on The Fair Marylene, a ship at the docks',
     'Ruby, Sapphire and Emerald jewels', "Needs the Festering Seafarer's Key from the Naval Boatshed.", ['Act5HarbourFaustusChestRewardPickedUp']),
    ('G5_2', 'Enter the Cisterns', "Smugglers' Cellar", "Loot the three Smugglers' Cellars", '3 rare items',
     'Each is down a ladder next to a checkpoint.', ['Act5SlumsBasementLandmarksComplete']),
    ('G5_2', 'Enter the Cisterns', 'The Fallen Sister', 'Kill Constance, Disgraced Nun, in the Humble Convent', '', '',
     ['SlumsNunLandmarkDefeated', 'Act5RareNunRewardPickedUp']),
    ('G5_2', 'Enter the Cisterns', 'Wretched Men', 'Kill the rare pack among the cages', '', '', ['Act5SlumsCagedLandmarkComplete']),
    ('G5_2', 'Enter the Cisterns', 'Ursea, Matron of the Slumborn', 'Kill Ursea, Matron of the Slumborn', 'Support Gem Lv4',
     'In the Orphanage. Kill her exploding children first.', ['SlumsBossDefeated']),
    ('G5_3_1', 'Enter the Plaza of Patrons', 'Obscure Filth', 'Kill the Ravenous Mimic', '', '',
     ['Act5CisternCockroachRareKilled', 'Act5CockroachManRewardPickedUp']),
    ('G5_3_1', 'Enter the Plaza of Patrons', "Smugglers' Stash", "Loot the two Smugglers' Stashes", '',
     'Rooms sealed behind running water: a switch on a wall nearby turns it off.', ['Act5CisternSmugglersStashesLooted']),
    ('G5_3_1', 'Enter the Plaza of Patrons', 'Stolen Fineries', 'Loot the Stolen Fineries', '', '', ['Act5CisternStolenArtChestLooted']),
    ('G5_5', 'Enter the Eternal Pantheon', "Sculptor's Courtyard", 'Kill Gnaeus, the Fell Sculptor', '', '',
     ['Act5PlazaSculptorRareKilled', 'Act5SculptorRewardPickedUp']),
    ('G5_5', 'Enter the Eternal Pantheon', 'The Profane Colossus', 'Kill The Profane Colossus', '',
     'At the fountain by the Eternal Pantheon. Takes extra fire damage.', ['G5_5FountainBossKilled']),
    ('G5_6', 'Locate Thrax, Cyclops of Trarthus', 'Cassius', 'Take the gear of Cassius, the Wounded', 'Full set of gear',
     'Pinned to a wall.', ['A5GladiatorTakenOffer3']),
    ('G5_6', 'Locate Thrax, Cyclops of Trarthus', 'Caged Beasts', 'Kill the three caged beasts', 'Skill Gem Lv13', '',
     ['GladiatorArenaRareDropTaken']),
    ('G5_7', 'Enter the Hallowed Tombs', 'Virtuous Statues', 'Solve the ring of statues: raise all eight staves', 'Random unique accessory',
     'Using a statue flips it and both next to it. Call a lowered one 1 and use 1, 3, 4, 6, 7 clockwise: only it changes. '
     'Three lowered in a row: use the middle one.', ['Act5TemplesStatuePuzzleRewardPickedUp', 'Act5TemplesPuzzleChestOpened']),
    ('G5_7', 'Enter the Hallowed Tombs', 'Shrine of the Dark Brother', 'Kill Severian, Cleric of Sin', '',
     'A switch on the altar at the end of the long hall opens the way down.', ['Act5TemplesSinClericKilled']),
    ('G5_7', 'Enter the Hallowed Tombs', 'Phanos, Last Disciple of Auria', 'Kill Phanos, Last Disciple of Auria', 'Currency',
     'Resists fire.', ['G5_7FallenGodBossKilled']),
    ('G5_8_1', 'Enter the Gardens of Cecilia', 'Noble Gravestones', 'Open the sarcophagus among the Noble Gravestones', "Artificer's Orb",
     'Monsters spawn when it opens.', ['Act5BlightedGraveyardAmbushRewardPickedUp']),
    ('G5_8_1', 'Enter the Gardens of Cecilia', 'Sanguar Tomb', 'Kill the Sanguar Acolyte in the Sanguar Tomb', 'Amulet',
     'Summon Varric, then use the Blood Basin.', ['G5_8_1VampireLandmarkAmuletPickedUp', 'G5_8_1SealedVampireComplete']),
    ('G5_8_1', 'Enter the Gardens of Cecilia', "Groundskeeper's Cottage", 'Kill Derian, Plagued Groundskeeper', '', '',
     ['Act5BlightedGraveyardCaretakerRareDead', 'Act5GroundskeeperRewardPickedUp']),
    ('G5_8_2', 'Find the Source of the Blight', 'Luminous Nest', 'Kill the Furious Broodmother in the Luminous Nest', 'Support Gem Lv5', '',
     ['Act5BlightedParasiteRewardPickedUp']),
    ('G5_8_2', 'Find the Source of the Blight', 'Guarded Tombs', 'Open the Guarded Tombs', '', '', ['Act5BlightedCryptSarcophagusLooted']),
    ('G5_9', 'Enter the Fallen Estates', 'Chess Board', 'Loot the two chests of the unfinished chess match',
     'Greater Mind Rune, Greater Body Rune', '', ['Act5GardensChessRewardPickedUp']),
    ('G5_9', 'Enter the Fallen Estates', 'The Paintress', 'Kill Anatolia, the Dawn Artist', 'Prismatic Ring', '', ['Act5GardensRareDropTaken']),
    ('G5_9', 'Enter the Fallen Estates', 'Hedge Maze', "Loot Cecilia's Hedge Maze", '', 'The chests in the corners hold the rares.',
     ['Act5GardensMazeComplete', 'Act5HedgeMazeRewardPickedUp']),
    ('G5_9', 'Enter the Fallen Estates', 'Abundant Greenery', 'Clear the overgrown greenhouse', '', '',
     ['Act5GardensGreenhouseComplete', 'Act5GreenhouseRewardPickedUp']),
    ('G5_10', 'Enter the Estate of the High Templar', 'Wine Cellar', 'Loot the Wine Cellar', '',
     'Down the stairs by a checkpoint, a chest in the far corner.', ['Act5EstatesWineCellarComplete', 'Act5WineCellarRewardPickedUp']),
    ('G5_10', 'Enter the Estate of the High Templar', 'Barren Courtyard', 'Kill the rare archer in the Barren Courtyard', '', '',
     ['Act5RareArcherRewardPickedUp']),
    ('G5_11', 'Meet Elwynian in the Dining Room', 'Gemcutting Device', 'Use the Gemcutting Device', "Gemcutter's Prism",
     'Ground floor, by a checkpoint.', ['DominusEstateGemCraftingReward', 'A5DominusEstateGemCraftingBenchUsed']),
    ('G5_11', 'Meet Elwynian in the Dining Room', 'Flaunted Wealth', 'Break the glass of the Flaunted Wealth display',
     'Exalted, Regal and Alchemy Orbs', 'Ground floor. Keep clicking the glass until it breaks.', []),
    ('G5_11', 'Meet Elwynian in the Dining Room', 'Bedchamber', "Loot the wardrobe in Dominus' Bedchamber", '',
     'Upper floor. The golden bust there opens a hidden room.', ['Act5DominusEstateWardrobeLooted']),
    ('G5_11', 'Meet Elwynian in the Dining Room', 'Inert Device', 'Clear the room of the old map device', '', '',
     ['Act5DominusEstateMapDeviceRoomComplete']),
    ('G5_12', 'Enter the Cradle of the Nine', 'Forbidden Treasure', "Loot the Smuggler's Stash", '',
     'At the opposite end from the Cradle entrance.', ['Act5UndercroftSmugglersStashLooted']),
    ('G5_12', 'Enter the Cradle of the Nine', 'Shuddering Pit', 'Kill the Writhing Terror in the Shuddering Pit', '', '',
     ['Act5UndercroftSpiderAmbushComplete', 'Act5SpiderAmbushRewardPickedUp']),
    ('G5_12', 'Enter the Cradle of the Nine', 'Pottery Storage', 'Break the Suspicious Vase and kill Bloodbilge', '', '',
     ['Act5UndercroftVaseMonsterLandmarkComplete', 'Act5VaseMonsterRewardPickedUp']),
    ('G5_4', 'Locate Armando, the Showman', "Madam's Quarters", 'Kill Madam Valora', '', '',
     ['Act5DenOfPleasureRareComplete', 'Act5DominatrixRewardPickedUp']),
    ('G5_13', 'Reach the Sarcophagus', 'The Library', "Take the Twilight Doctrine in the Children's Library and use it", 'Experience',
     'In a lower bookshelf.', ['Act5CradleLibraryScrollUsed']),
    ('G5_13', 'Reach the Sarcophagus', 'Private Study', "Loot the two chests in Oriana's Private Study", '', '', ['Act5CradleOrianasOfficeLooted']),
    ('G5_13', 'Reach the Sarcophagus', "Headmaster's Office", 'Kill Rector Austerus', '', '',
     ['Act5CradleHeadmasterKilled', 'Act5HeadmasterRewardPickedUp']),
    ('G5_14', 'Defeat Nero, Pontifex of Utopia', 'Ornate Reserves', 'Click the four display cases of the Ornate Reserves',
     'Exalted and Regal Orbs', '', ['Act5ProcessionCurrencyTaken']),
    ('G5_14', 'Enter the Noble Terraces', 'Display of Heresy', 'Kill Sicarius, Hand of Truth', '', '',
     ['Act5ProcessionAssassinKilled', 'Act5TwilightAssassinRewardPickedUp']),
    ('G5_15', 'Defeat Magnus, Gavel of the Saviour', 'Felicitous Toll', 'Ring the bell of Felicity', 'Orbs of Alchemy', '',
     ['Act5NobleTerracesAlchemyBellUsed']),
    ('G5_15', 'Defeat Magnus, Gavel of the Saviour', 'Hopeful Toll', 'Ring the bell of Hope', 'Orbs of Chance', '',
     ['Act5NobleTerracesChanceBellUsed']),
    ('G5_15', 'Defeat Magnus, Gavel of the Saviour', 'Auspicious Toll', 'Ring the bell of Auspice', 'Greater Regal Orbs', '',
     ['Act5NobleTerracesRegalBellUsed']),
    ('G5_16', 'Defeat Lumerius, the Saviour', 'Twilight Tithings', 'Loot the three Twilight Tithings rooms', '',
     'Easy-to-miss doors in the plaza walls.', ['Act5SquareOfTheSaviourLandmarkChestsLooted']),
    ('G6_2', 'Defeat Asala, the Divine Sekhema', 'Court of Sacred Waters', 'Speak to Kaladi, the Water Priestess, and pick a unique item',
     'A unique item of your choice', 'The way in is beside a waterfall, near a checkpoint.',
     ['G6_2UniqueGiftTaken', 'Act6AsalasDreamWaterfallRewardTaken']),
    ('G6_2', 'Defeat Asala, the Divine Sekhema', "Asala's Ambition", 'Wake and kill the Reverent Warden', '', 'Walk up to the statue.',
     ['Act6AsalasDreamAmbushComplete', 'Act6IvoryLegionRewardPickedUp']),
    ('G6_3', 'Defeat Doryani, the Prodigium', "Doryani's Failure", 'Kill the Discarded Prototype', '', 'A round chamber; not always there.',
     ['Act6DoryanisDreamRareDead', 'Act6DoryanisWatcherRewardPickedUp']),
    ('G6_4', 'Defeat Tavakai, the Ngakuramakoi', "Tavakai's Desperation", 'Kill the Shell of Akoya', 'Jade Amulet', '',
     ['Act6JadeAkoyaRewardPickedUp']),
    ('G6_6_1', 'Enter the Nexus of Nightmare', '', 'Fight the two Essences on the way', '2 Essences', '', ['G6_6_1_EssencesCompleted']),
    ('G6_6_2', 'Defeat the Beast', '', 'Open the two Strongboxes', '2 Strongboxes', 'In the second and third parts of the zone.',
     ['G6_6_2_StrongboxesCompleted']),
]

# The campaign's last two points are not the Beast's drop but Doryani's reward in the Ziggurat
# Refuge (QuestRewardOffers A6BeastQuest).
LAST_BOOK = ('act6.a6beast.use-the-book-of-specialisation', 'G_Endgame_Town',
             'Speak to Doryani again, take the Book of Specialisation and use it', '+2 Skill Points',
             'Easy to miss: follow Doryani down the stairs and talk to him again.', 'BeastKilled-InterludeFinalSkillBookUsed')


def add_loot(act, route, flag_row):
    """Puts one act's LOOT_STEPS into its route, each before the step it names (its last one of that
    text in the area), and the QUEST_EXTRAS on the steps they name."""
    by_id = {o['id']: o for o in route}
    for sid, (label, reward, how) in QUEST_EXTRAS.items():
        if not sid.startswith(f'act{act}.'):
            continue
        o = by_id[sid]
        if label:
            o['target']['label'] = label
        if reward:
            o['rewards'] = [reward]
        o['target']['guidance'] = how
    for area, before, label, text, reward, how, done in LOOT_STEPS:
        if not area.startswith(f'G{act}_'):
            continue
        assert all(f in flag_row for f in done), (label, done)
        at = max(i for i, o in enumerate(route) if o['text'] == before and area in o['target']['allowedAreaCodes'])
        boss = text == f'Kill {label}'
        route.insert(at, dict(id=f'act{act}.loot.{slug(label or text)}', areaName='', text=text, optional=True,
                              target=dict(kind='Boss' if boss else 'QuestObject' if label else 'NonSpatial', label=label,
                                          allowedAreaCodes=[area], guidance=how),
                              rewards=[reward] if reward else [], doneFlags=done, rewardFlag=None))
    if act == '6':
        sid, area, text, reward, how, flag = LAST_BOOK
        route.append(dict(id=sid, areaName='', text=text, optional=True,
                          target=dict(kind='NonSpatial', allowedAreaCodes=[area], guidance=how),
                          rewards=[reward], doneFlags=[flag], rewardFlag=flag))

# Main quests done inside another one, by the objective they follow: Act 6's three Dreams are freed
# while finding a way into Oriana's (in any order; listed as Quest has them).
QUEST_INSIDE = {q: ('A6Beast', "Find a way to access Oriana's Dream") for q in ('A6Asala', 'A6Doryani', 'A6Tavakai')}

# Where a side quest starts when its first states name no area: the Waterwheel at the Hideaway's
# well (Act5TownElwynianWellUsed), Thrax's quest with Cedrus summoned in the Plaza of Patrons.
QUEST_START = {'Act5WaterWheel': 'G5_town', 'Act5TrarthanGladiator': 'G5_5'}

# Side quests another quest's step opens, by that step: Rafe in the Undercroft sends you to the
# Blighted Crypt and the Den of Pleasure (their map pins wait for his flags, MapPins.QuestFlags1),
# which is why those areas are levels 58-59.
QUEST_AFTER = {q: ('Act5UndercroftRafe', 'Ask Rafe about the Forbidden Treasure')
               for q in ('Act5BlightedGraveyard', 'Act5DenOfPleasure')}

# Quests whose states are not one path, by hand: "The Rat Eater" has a state for every order of
# Rafe's three topics and three leads. (objective, area, flags that mark it done.)
QUEST_STEPS = {'Act5UndercroftRafe': [
    ('Find the Deranged Man', 'G5_12', ['Act5UndercroftRafeSeen']),
    ('Ask Rafe about the Blighted Crypt', 'G5_12', ['Act5UndercroftRafeCryptTopicDone']),
    ('Ask Rafe about the Den of Pleasure', 'G5_12', ['Act5UndercroftRafeDenTopicDone']),
    ('Ask Rafe about the Forbidden Treasure', 'G5_12', ['Act5UndercroftRafeTreasureTopicDone']),
    ('Locate the Forbidden Treasure in the Cisterns', 'G5_3_1', ['Act5PrisonerSuppliesQuestComplete', 'A5CisternRafeStashLooted']),
]}

# States 1.0 cannot reach: the Interludes' Titan's head, which the Waterwheel's Mysterious Vial
# replaced (QuestRewardOffers Act5IceCistern), and the quest's end after it.
DROPPED_STATES = {('Act5WaterWheel', "Use the Molten One's Gift"), ('Act5WaterWheel', 'Quest Complete', 2)}


def side_states(states):
    """A side quest's states as one path: without a state its own earlier ones rule out (Missing a
    flag they set: the Waterwheel's "Explore the Cisterns" for who skipped Elwynian), nor the other
    branch of one that wants a flag missing (Thrax's book from Elwynian once Act 5 is over, instead
    of from Cedrus).

    shortcut: a state that waits for a flag the next state sets ("Do X" with X missing) would drop
    that next state; no 1.0 side quest has one (QUEST_STEPS covers Rafe's). Tell the two apart by
    the flag being set by the quest's own objective if one turns up."""
    nums = lambda v: set(int(x) for x in re.findall(r'\d+', v or ''))
    kept, known, other = [], set(), set()
    for st in states:
        present, missing = nums(st['FlagsPresent']), nums(st['FlagsMissing'])
        if missing & known or present & other:
            continue
        kept.append(st)
        known |= present
        other |= missing - known
    return kept


def place(route, objectives, at):
    """Puts a side quest's steps into the route from index `at` on, each where the main story is in
    its area, before the step that leaves it; a step in an area the main story has done with goes
    right after the one before. Returns the index after the last."""
    for o in objectives:
        area = (o['target']['allowedAreaCodes'] or [''])[0]
        main = [i for i in range(at, len(route)) if not route[i]['optional'] and area in route[i]['target']['allowedAreaCodes']]
        if main:
            last = main[-1]
            at = last if route[last]['target']['kind'] == 'AreaTransition' else last + 1
        route[at:at] = [o]
        at += 1
    return at


def quest_objectives(csvdir, act, flag_names):
    """One act's steps from QuestStates, in the route's objective format: each state's objective in
    order, done when the flags of the state after it are set. Main quests in Quest order; a side
    quest's steps where the main story is in their area. Also the names the objectives give areas
    the export has no WorldAreas row for yet ("Explore the Plaza of Patrons" in G5_5).

    shortcut: where a side quest starts and what opens it is by hand (QUEST_START, QUEST_AFTER);
    replace with a hand-made route (domistae's) once one covers the act."""
    rows = lambda name: list(csv.DictReader(open(f'{csvdir}/{name}.csv', encoding='utf-8')))
    nums = lambda v: [int(x) for x in re.findall(r'\d+', v or '')]
    world_areas = rows('WorldAreas')
    areas_by_row = {int(a['rownum']): a['Id'] for a in world_areas}
    # "Visited-G5_Town" is the flag of G5_town.
    code = {a['Id'].lower(): a['Id'] for a in world_areas}
    visited_area = lambda f: code.get(f[len('Visited-'):].lower(), f[len('Visited-'):])
    if not release_campaign(csvdir):
        return [], {}
    quests = [q for q in campaign_quests(csvdir) if q['Act'] == act]
    by_quest = {}
    for st in rows('QuestStates'):
        by_quest.setdefault(st['Quest'], []).append(st)
    flag_row = {n: r for r, n in flag_names.items()}
    connected = {}
    for a in world_areas:
        connected[a['Id']] = {a['Id']} | {areas_by_row[i] for i in nums(a['Connections']) if i in areas_by_row}
    names, main, side, inside, seen, rewarded = {}, [], [], {}, set(), set()
    # Before its first "Visited-" flag a quest is where the act starts: Act 5 opens on the Harbour.
    first = f'G{act}_1' if f'Visited-G{act}_1' in flag_names.values() else ''

    def new_id(q, text):
        sid = f'act{act}.{slug(q["Id"])}.{slug(text)}'
        while sid in seen:
            sid += '-again'
        seen.add(sid)
        return sid

    for q in quests:
        if q['Id'] in QUEST_STEPS:
            side.append((q['Id'], [dict(id=new_id(q, text), areaName='', text=text, optional=True,
                                        target=dict(kind='NonSpatial', allowedAreaCodes=[area]), rewards=[],
                                        doneFlags=done, rewardFlag=None) for text, area, done in QUEST_STEPS[q['Id']]]))
            continue
        states = sorted(by_quest.get(q['rownum'], []), key=lambda st: -int(st['Order']))
        text_of = lambda st: ' '.join((st['Message'] or st['Text']).split())
        states = [st for st in states if (q['Id'], text_of(st)) not in DROPPED_STATES
                  and (q['Id'], text_of(st), int(st['Order'])) not in DROPPED_STATES]
        if q['Type'] != '0':
            states = side_states(states)
        out, here = [], first if q['Type'] == '0' else QUEST_START.get(q['Id'], '')
        for st, after in zip(states, states[1:]):
            present = [flag_names[i] for i in nums(st['FlagsPresent'])]
            done = [flag_names[i] for i in nums(after['FlagsPresent'])]
            done = [f for f in done if f not in present] or done
            text = text_of(st)
            if not text:
                continue
            visited = [visited_area(f) for f in present if f.startswith('Visited-')]
            reached = [visited_area(f) for f in done if f.startswith('Visited-')]
            here = visited[0] if visited else here
            m = re.match(r'(Explore|Enter|Locate|Travel to)\s+(the\s+)?(.+?)\.?$', text)
            if m and (visited or reached or here) and int(st['Order']) > 0:
                names.setdefault((visited or [here])[0] if m.group(1) == 'Explore' else (reached or visited or [here])[0],
                                 (m.group(2) or '').title() + m.group(3))
            target = dict(kind='NonSpatial', allowedAreaCodes=[here] if here else [])
            boss = re.match(r'(Defeat|Kill|Slay)\s+(.+?)\.?$', text)
            if reached and reached[0] != here:
                target.update(kind='AreaTransition', destinationAreaCode=reached[0])
            elif boss:
                target.update(kind='Boss', label=boss.group(2))
            if reached:
                here = reached[0]
            if text == 'Quest Complete':
                continue
            if out and out[-1]['text'] == text:  # a count ("Search the Estate for Busts" x4): done at the last
                out[-1]['doneFlags'] = done[:2]
                continue
            reward, reward_flag = QUEST_REWARDS.get((q['Id'], text), (None, None))
            rewarded |= {(q['Id'], text)} if reward else set()
            out.append(dict(id=new_id(q, text), areaName='', text=text, optional=q['Type'] != '0', target=target,
                            rewards=[reward] if reward else ['Quest reward'] if 'reward' in text.lower() else [],
                            doneFlags=done[:2], rewardFlag=reward_flag))
        # A side quest's opening steps, before it names an area, are in the first area it does name.
        start = next((a for o in out for a in o['target']['allowedAreaCodes']), '') or \
            next((o['target']['destinationAreaCode'] for o in out if 'destinationAreaCode' in o['target']), '')
        for o in out:
            t = o['target']
            t['allowedAreaCodes'] = t['allowedAreaCodes'] or ([start] if start else [])
            if t.get('destinationAreaCode') in t['allowedAreaCodes']:
                t['kind'] = 'NonSpatial'
                del t['destinationAreaCode']
        if not start.startswith('G'):  # a league's quest (Conquerors areas)
            continue
        if q['Id'] in QUEST_INSIDE:
            inside[q['Id']] = out
        elif q['Type'] == '0':
            main.append(out)
        else:
            side.append((q['Id'], out))
    route = [o for objectives in main for o in objectives]
    after = {}  # where the next quest inside, or opened by, the same objective goes
    for qid, (host, text) in QUEST_INSIDE.items():
        if qid in inside:
            at = after.get((host, text))
            if at is None:
                at = next(i for i, o in enumerate(route) if o['id'].split('.')[1] == slug(host) and o['text'] == text)
            route[at + 1:at + 1] = inside[qid]
            after[(host, text)] = at + len(inside[qid])
    # A side step the main story already has (the Waterwheel's "Enter the Cisterns") is left out.
    main_done = {tuple(o['doneFlags']) for o in route}
    side = [(qid, [o for o in out if tuple(o['doneFlags']) not in main_done]) for qid, out in side]
    # Quests another one opens go after it.
    for qid, objectives in sorted(side, key=lambda s: s[0] in QUEST_AFTER):
        if not objectives:
            continue
        if qid in QUEST_AFTER:
            host, text = QUEST_AFTER[qid]
            at = after.get((host, text))
            if at is None:
                at = next(i for i, o in enumerate(route) if o['id'].split('.')[1] == slug(host) and o['text'] == text) + 1
        else:
            # From the main story's first step in the quest's first area, or (an area off the main
            # story: the Grand Arena) its last step in an area next to it.
            start = objectives[0]['target']['allowedAreaCodes'][0]
            at = next((i for i, o in enumerate(route) if not o['optional'] and start in o['target']['allowedAreaCodes']), None)
            if at is None:
                near = connected.get(start, set())
                at = max((i for i, o in enumerate(route) if not o['optional'] and near & set(o['target']['allowedAreaCodes'])),
                         default=len(route) - 1) + 1
        end = place(route, objectives, at)
        if qid in QUEST_AFTER:
            after[QUEST_AFTER[qid]] = end
    missing = {k for k in QUEST_REWARDS if k[0] in {q['Id'] for q in quests}} - rewarded
    assert not missing, f'quest rewards with no objective: {sorted(missing)}'
    unknown = {f for steps in QUEST_STEPS.values() for _, _, done in steps for f in done} - set(flag_row)
    assert not unknown, f'hand-made steps with unknown flags: {sorted(unknown)}'
    by_id = {o['id']: o for o in route}
    for sid, (label, globs) in PLACES.items():
        if sid.startswith(f'act{act}.'):
            t = by_id[sid]['target']
            assert t['kind'] == 'NonSpatial', sid
            t.update(kind='Place', label=label, metadataGlobs=[globs] if globs else [])
    add_loot(act, route, flag_row)
    return route, names


def main(objdir, csvdir, dst, domistae):
    areas = list(csv.DictReader(open(f'{csvdir}/WorldAreas.csv', encoding='utf-8')))
    flag_row = {r['Id']: int(r['rownum']) for r in csv.DictReader(open(f'{csvdir}/QuestFlags.csv', encoding='utf-8'))}
    release = release_campaign(csvdir)
    chapters_used = [c for c in CHAPTERS if not (release and c == 'interludes')]
    in_use = lambda step: step.split('.')[0] in chapters_used
    for step, names in DONE_FLAGS.items():
        assert not in_use(step) or all(n in flag_row for n in names), (step, names)
    for step, name in [*REWARD_FLAGS.items(), *MISSED_FLAGS.items()]:
        assert not in_use(step) or name in flag_row, (step, name)
    nums = lambda s: [int(x) for x in re.findall(r'\d+', s or '')]
    code_of = {int(a['rownum']): a['Id'] for a in areas}
    by_code = {a['Id']: a for a in areas}
    monsters = list(csv.DictReader(open(f'{csvdir}/MonsterVarieties.csv', encoding='utf-8')))
    area_bosses = {a['Id']: nums(a['Bosses_MonsterVarietiesKeys']) for a in areas}
    by_name = {}
    for a in areas:  # campaign areas only, so "Clearfell" is not a map of the same name
        if a['Act'] in ('1', '2', '3', '4', '5', '6') and not a['Id'].startswith(('Map', 'Hideout')):
            by_name.setdefault(norm(a['Name']), a['Id'])

    # NPC display name -> their game paths (NPCs.csv), so a "Talk to Zarka" step can lead to Zarka:
    # the route data names NPCs only in Act 1. The generic Metadata/NPC/NPC path and hideout
    # decorations are left out; "The Hooded One" also answers to "Hooded One".
    npc_paths, npc_display = {}, {}
    # An NPC with no path of its own there (Farrow, Matiki) is matched by its name inside the path
    # (Act 1's Farrow is .../npc/farrowact1dungeon).
    # The entity is the row's Id (trailing underscores tell duplicate rows apart), or for one that is
    # summoned, the monster in Metadata; Metadata is the base type, Metadata/NPC/NPC, for most.
    for r in csv.DictReader(open(f'{csvdir}/NPCs.csv', encoding='utf-8')):
        found = {p.rstrip('_') for p in (r['Id'], r['Metadata'])
                 if p.startswith('Metadata/') and p != 'Metadata/NPC/NPC' and 'HideoutDecorations' not in p}
        for name in {r['Name'], r['ShortName']}:
            name = (name or '').split(',')[0].strip()
            if len(name) < 3:
                continue
            for n in {name, name[4:] if name.startswith('The ') else name}:
                npc_paths.setdefault(n.lower(), set()).update(found)
                npc_display.setdefault(n.lower(), name)
    for n, paths in npc_paths.items():
        if not paths and len(n) >= 5 and ' ' not in n:
            paths.add(n)
    npc_names = sorted((n for n in npc_paths if npc_paths[n]), key=len, reverse=True)

    def npcs_in(text):
        """The NPCs a step's text names, in the order it names them: (display name, their paths)."""
        found, taken = [], []
        low = fix(text).lower()
        for n in npc_names:
            for m in re.finditer(r'(?<![a-z])' + re.escape(n) + r'(?![a-z])', low):
                if any(a < m.end() and m.start() < b for a, b in taken):
                    continue
                taken.append((m.start(), m.end()))
                found.append((m.start(), n))
        found.sort()
        return [n for _, n in found]

    steps, unresolved, previous = [], 0, ''
    stale = set()
    flag_names = {int(r['rownum']): r['Id'] for r in csv.DictReader(open(f'{csvdir}/QuestFlags.csv', encoding='utf-8'))}
    chapters, quest_names = [], {}
    for chapter in chapters_used:
        objectives, missing = apply_055(json.load(open(f'{objdir}/{chapter}.json', encoding='utf-8-sig'))['objectives'])
        objectives = [o for o in objectives if not (release and o['id'] in DROPPED_10)]
        stale |= {m for m in missing if m.startswith(chapter + '.')}
        chapters.append((CHAPTERS.index(chapter), objectives))
    for index, act in QUEST_ROUTE_ACTS.items():
        objectives, names = quest_objectives(csvdir, act, flag_names)
        chapters.append((index, objectives))
        quest_names.update(names)
    passives = bonus_passives(csvdir) if release else {}
    bonus_used = set()
    for index, objectives in chapters:
        if index in QUEST_ROUTE_ACTS:
            previous = ''  # a new act starts nowhere the last one ended
        for o in objectives:
            if o['id'] in BONUS_REWARDS and passives:
                was, flags = BONUS_REWARDS[o['id']]
                assert was in o['rewards'], (o['id'], was, o['rewards'])
                at = o['rewards'].index(was)
                o['rewards'][at:at + 1] = bonus_text(passives, flags)
                if len(flags) == 1:
                    o['rewardFlag'] = o.get('rewardFlag') or flags[0]
                bonus_used |= set(flags)
            t = o.get('target') or {}
            area = ((t.get('allowedAreaCodes') or ['']) or [''])[0]
            if not area:
                key = norm(o['areaName'])
                area = by_name.get(key) or next((c for n, c in by_name.items() if key and (key in n or n in key)), '')
            if not area:
                unresolved += 1
                area = previous  # the route stays where it was
            previous = area
            # A talk step with no entity of its own: the NPCs its text names.
            kind_name = KINDS.get(t.get('kind'), 'None')
            globs = GLOB_FIXES.get(o['id']) or '|'.join(t.get('metadataGlobs') or [])
            label = fix(t.get('label', ''))
            if not globs and kind_name == 'Boss':
                globs = area_boss_globs(area, label, area_bosses, monsters)
            if not globs and kind_name in ('Npc', 'None', 'NonSpatial') and re.search(r'\b(talk|speak)', o['text'], re.I):
                named = npcs_in(o['text'])
                if named:
                    globs = '|'.join(sorted({p for n in named for p in npc_paths[n]}))
                    kind_name = 'Npc'
                    if label in ('', 'Quest NPC', 'Dialogue'):
                        label = npc_display[named[0]]
            completion = (o.get('completion') or {}).get('kind') or ''
            optional = bool(o.get('optional'))
            rewards = ', '.join(fix(r) for r in (o.get('rewards') or []))
            priority = 'Main' if not optional else ('Useful' if rewards else 'Skippable')
            steps.append(dict(
                id=o['id'], chapter=index, branch=o.get('branch') or '', area=area,
                text=fix(o['text']), kind=kind_name, label=label,
                globs=globs, destination=t.get('destinationAreaCode') or '',
                boss=completion == 'BossDefeated', rewards=rewards, guidance=fix(t.get('guidance', '')),
                priority=priority,
                flags=([flag_row[n] for n in DONE_FLAGS.get(o['id'], o.get('doneFlags', []))] + [-1, -1])[:2],
                reward_flag=flag_row[REWARD_FLAGS.get(o['id']) or o.get('rewardFlag')] if REWARD_FLAGS.get(o['id']) or o.get('rewardFlag') else -1,
                missed_flag=flag_row[MISSED_FLAGS[o['id']]] if o['id'] in MISSED_FLAGS else -1))

    # An "enter X" step is done by X's Visited flag, but only on the route's first way into X: a later
    # step back into X would tick at once, and take the steps before it along.
    # The flag is the area's own FlagOnEntered (Mawdun Quarry, G2_10_1, sets Visited-G2_10), not one
    # areas share (EnteredHideout).
    entered = [(a['Id'], (nums(a['FlagOnEntered']) or [None])[0]) for a in areas]
    shared = Counter(f for _, f in entered)
    enter_flag = {code: f for code, f in entered if f is not None and shared[f] == 1}
    seen = set()
    for s in steps:
        seen.add(s['area'])
        d = s['destination']
        flag = enter_flag.get(d, flag_row.get(f'Visited-{d}'))
        if s['kind'] == 'AreaTransition' and d and d not in seen and s['flags'][0] == -1 and flag is not None:
            s['flags'] = [flag, -1]
        if d:
            seen.add(d)
    assert not stale, f'0.5.5 changes for steps the objectives no longer have: {sorted(stale)}'
    # The other tattoo of each trial is the choice not made (MISSED_FLAGS).
    unused = set(passives) - bonus_used - set(MISSED_FLAGS.values())
    assert not unused, f'bonus passives no step gives: {sorted(unused)}'
    # The place the game's hint names is on the route, in the same act, by the step that gives the
    # reward: a reward step moved to the wrong act or zone fails here.
    # The Goddess of Justice stands in the Abandoned Prison chapel (every route guide); the hint
    # names Solitary Confinement, the zone behind it.
    hint_wrong = {'act4.abandoned-prison-frag-matiki.open-chapel-kill-forael-use-goddess-of-justice-flask-choice'}
    hints = bonus_hints(csvdir) if passives else {}
    for at, s in enumerate(steps):
        if s['id'] not in BONUS_REWARDS or s['id'] in hint_wrong or not hints:
            continue
        seen = {norm(by_code[c]['Name']) for t in steps[:at + 1] if t['chapter'] == s['chapter']
                for c in (t['area'], t['destination']) if c in by_code}
        for flag in BONUS_REWARDS[s['id']][1]:
            hint = f' {norm(hints[flag])} '
            assert any(n and f' {n} ' in hint for n in seen), f'{s["id"]}: the game says {hints[flag]!r}'

    # Each zone's visual cue, by its name on the act page (a zone visited twice has it once).
    tips = {}
    for page in ('act1', 'act2', 'act3', 'act4', *(('act5', 'act6') if release else ('interludes',))):
        parser = CuePage()
        parser.feed(open(f'{domistae}/poe2_{page}_guide.html', encoding='utf-8').read())
        for zone, cues in parser.cues.items():
            key = norm(zone)
            code = by_name.get(key) or next((c for n, c in by_name.items() if key and (key in n or n in key)), '')
            assert code, f'no area for the cue zone {zone!r}'
            tips[code] = ' '.join(cues)

    used = {s['area'] for s in steps} | {s['destination'] for s in steps if s['destination']}
    campaign = [a for a in areas if a['Act'] in ('1', '2', '3', '4', '5', '6') or a['Id'] in used]
    # Areas the quest objectives name that the export has no row for yet (Act 5 before 1.0).
    for code, name in sorted(quest_names.items()):
        if code in used and code not in by_code:
            enter = flag_row.get(f'Visited-{code}')
            campaign.append(dict(Id=code, Name=name, FlagOnEntered=f'[{enter}]' if enter is not None else '[]',
                                 Connections='[]', IsTown='1' if code.endswith('_Town') else '', HasWaypoint=''))
    out = [
        '#pragma once',
        '',
        '// Generated by scripts/gen_campaign_data.py from FurkanCodes/POE2Radar Campaign/Data (MIT, built from',
        '// domistae/poe2-leveling, MIT), brought up to domistae\'s 0.5.5 route, with domistae\'s visual cues and',
        '// the PoE2 data export (WorldAreas, QuestFlags, NPCs). Do not edit by hand.',
        '',
        '#include <cstdint>',
        '',
        'namespace RadarCampaignData {',
        '',
        '// Place: an objective that only says where to be; its label is a landmark there that is not its own.',
        'enum class Kind : uint8_t { None, Npc, QuestObject, Boss, AreaTransition, Waypoint, NonSpatial, Place };',
        '// Main story (red), a side step worth a reward (yellow), one without (gray).',
        'enum class Priority : uint8_t { Main, Useful, Skippable };',
        '',
        'struct Step {',
        '    const char* id;',
        '    uint8_t chapter;          // 0-3 Acts 1-4, 4 the Interludes, 5-6 Acts 5-6',
        '    const char* branch;       // an Interlude part, done in any order; empty elsewhere',
        '    const char* area;         // WorldAreas code',
        '    const char* text;',
        '    Kind kind;',
        '    const char* label;        // what to go to',
        '    const char* globs;        // entity path globs, \'|\'-separated',
        '    const char* destination;  // area code an exit leads to',
        '    bool bossDefeated;        // done when the boss is seen dead',
        '    const char* rewards;',
        '    const char* guidance;',
        '    Priority priority;',
        '    int doneFlags[2];         // QuestFlags rows that mark it done (any), -1 none',
        '    int rewardFlag;           // QuestFlags row set when its permanent reward is taken, -1 none',
        '    int missedFlag;           // QuestFlags row set when that reward is given up for another, -1 none',
        '};',
        '',
        'struct Area {',
        '    const char* code;',
        '    const char* name;',
        '    int enterFlag;            // QuestFlags row set on first entering, -1 = none',
        '    const char* connections;  // area codes, \'|\'-separated',
        '    bool town;',
        '    bool waypoint;',
        '    const char* tip;          // how to find the way in this zone (domistae\'s visual cue), or ""',
        '};',
        '',
        f'inline constexpr Step kSteps[{len(steps)}] = {{',
    ]
    for s in steps:
        out.append(f'    {{{cstr(s["id"])}, {s["chapter"]}, {cstr(s["branch"])}, {cstr(s["area"])}, {cstr(s["text"])}, '
                   f'Kind::{s["kind"]}, {cstr(s["label"])}, {cstr(s["globs"])}, {cstr(s["destination"])}, '
                   f'{"true" if s["boss"] else "false"}, {cstr(s["rewards"])}, {cstr(s["guidance"])}, '
                   f'Priority::{s["priority"]}, {{{s["flags"][0]}, {s["flags"][1]}}}, {s["reward_flag"]}, {s["missed_flag"]}}},')
    out += ['};', '', f'inline constexpr Area kAreas[{len(campaign)}] = {{']
    for a in campaign:
        flag = (nums(a['FlagOnEntered']) or [-1])[0]
        conns = sorted({code_of[x] for x in nums(a['Connections']) if x in code_of})
        yes = lambda v: 'true' if v in ('1', 'True', 'true') else 'false'
        out.append(f'    {{{cstr(a["Id"])}, {cstr(a["Name"])}, {flag}, {cstr("|".join(conns))}, '
                   f'{yes(a["IsTown"])}, {yes(a["HasWaypoint"])}, {cstr(tips.get(a["Id"], ""))}}},')
    out += ['};', '', 'struct Npc {', '    const char* name;', "    const char* globs;  // entity path globs, '|'-separated", '};', '',
            f'inline constexpr Npc kTownNpcs[{len(TOWN_NPCS)}] = {{']
    for name in TOWN_NPCS:
        out.append(f'    {{{cstr(name)}, {cstr("|".join(sorted(npc_paths[name.lower()])))}}},')
    out += ['};', '', '} // namespace RadarCampaignData', '']
    open(dst, 'w', encoding='utf-8', newline='\n').write('\n'.join(out))
    missing = sorted(c for c in used if c and c not in by_code and c not in quest_names)
    unused = sorted({s for s in set(DONE_FLAGS) | set(REWARD_FLAGS) if in_use(s)} - {s['id'] for s in steps})
    assert not unused, unused
    print(f'steps={len(steps)} areas={len(campaign)} area-by-name-or-inherited={unresolved} unknown-codes={missing} '
          f'tips={len(tips)}')


if __name__ == '__main__':
    main(*sys.argv[1:5])
