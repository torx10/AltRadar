"""Generate data/CampaignData.h: the campaign route and the area graph.

    python scripts/gen_campaign_data.py <objectives dir> <PoE2 csv dir> data/CampaignData.h

<objectives dir>: Campaign/Data/Objectives of FurkanCodes/POE2Radar (MIT), itself built from
domistae/poe2-leveling (MIT): act1..act4.json and interludes.json, in route order.
<PoE2 csv dir>: repoe-fork/dat-export current/poe2/heuristics/csv (WorldAreas, QuestFlags, NPCs).
"""
import csv
import glob
import json
import re
import sys

CHAPTERS = ['act1', 'act2', 'act3', 'act4', 'interludes']

# Steps the quest flags mark done (any of the flags); Act 1 checked against a character that
# finished it. Bosses and rewards the flags name; the end-of-act talks end with The Hooded One, whose flag
# the game itself requires before "Travel East". Candlemass is left out: two Ogham Manor boss flags
# exist and which is his is not known.
DONE_FLAGS = {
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
    'act1.ogham-farmlands.open-lute-box': ['UnaLuteQuestDeliveredLute'],
    'act1.ogham-village.defeat-executioner': ['G1_13_2ExecutionerBossKilled', 'ExecutionerSlain'],
    'act1.ogham-manor.defeat-geonor': ['IronCountKilled'],
    'act1.clearfell-town.collect-end-rewards': ['HoodedOneEndOfActGossipSeen'],
    'act1.clearfell-town.follow-beast-trail': ['HoodedOneEndOfActGossipSeen'],
    # Acts 2-4 and the Interludes: bosses by their area's kill flag, and quest items picked up or
    # used, matched by hand from QuestFlags (only where one flag clearly is that step).
    'act2.vastiri-outskirts.kill-rathbreaker': ['G2_1RathbreakerBossKilled', 'RathbreakerDefeated'],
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
    'act4.the-excavation.kill-benedictus-precursor-forge-talk-to-hooded-one': ['G4_10TwilightOverseerBossKilled'],
    'act4.heart-of-the-tribe.kill-tavakai-final-act-4-boss-talk-to-him': ['G4_11_2TavakaiKilled'],
    'interludes.interlude-5-3-mount-kriar-the-glad.slay-lythara-the-wayward-spear-40-spirit-spirit-gem-order-dependent-gemc': ['P3_2BossDefeated'],
    'interludes.interlude-5-3-mount-kriar-the-glad.slay-stormgore-the-guardian-lightning-reanimating-robots': ['P3_6BossDefeated'],
    'interludes.interlude-5-3-mount-kriar-the-glad.defeat-to-advance-the-fate-of-the-vaal-storyline': ['P3_7BossDefeated'],
}
KINDS = {None: 'None', 'Npc': 'Npc', 'QuestObject': 'QuestObject', 'Boss': 'Boss',
         'AreaTransition': 'AreaTransition', 'WaypointIcon': 'Waypoint', 'NonSpatial': 'NonSpatial'}


def cstr(s):
    out = []
    for b in (s or '').encode('utf-8'):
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
        if '\u00e2' not in s and '\u00c3' not in s:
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


def main(objdir, csvdir, dst):
    areas = list(csv.DictReader(open(f'{csvdir}/WorldAreas.csv', encoding='utf-8')))
    flag_row = {r['Id']: int(r['rownum']) for r in csv.DictReader(open(f'{csvdir}/QuestFlags.csv', encoding='utf-8'))}
    for step, names in DONE_FLAGS.items():
        assert all(n in flag_row for n in names), (step, names)
    nums = lambda s: [int(x) for x in re.findall(r'\d+', s or '')]
    code_of = {int(a['rownum']): a['Id'] for a in areas}
    by_code = {a['Id']: a for a in areas}
    by_name = {}
    for a in areas:  # campaign areas only, so "Clearfell" is not a map of the same name
        if a['Act'] in ('1', '2', '3', '4', '6') and not a['Id'].startswith(('Map', 'Hideout')):
            by_name.setdefault(norm(a['Name']), a['Id'])

    # NPC display name -> their game paths (NPCs.csv), so a "Talk to Zarka" step can lead to Zarka:
    # the route data names NPCs only in Act 1. The generic Metadata/NPC/NPC path and hideout
    # decorations are left out; "The Hooded One" also answers to "Hooded One".
    npc_paths, npc_display = {}, {}
    # An NPC with no path of its own there (Farrow, Matiki) is matched by its name inside the path
    # (Act 1's Farrow is .../npc/farrowact1dungeon).
    for r in csv.DictReader(open(f'{csvdir}/NPCs.csv', encoding='utf-8')):
        path = r['Metadata']
        usable = path and path != 'Metadata/NPC/NPC' and 'HideoutDecorations' not in path
        for name in {r['Name'], r['ShortName']}:
            name = (name or '').split(',')[0].strip()
            if len(name) < 3:
                continue
            for n in {name, name[4:] if name.startswith('The ') else name}:
                paths = npc_paths.setdefault(n.lower(), set())
                if usable:
                    paths.add(path)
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
    for chapter in CHAPTERS:
        for o in json.load(open(f'{objdir}/{chapter}.json', encoding='utf-8-sig'))['objectives']:
            t = o.get('target') or {}
            area = (t.get('allowedAreaCodes') or [''])[0]
            if not area:
                key = norm(o['areaName'])
                area = by_name.get(key) or next((c for n, c in by_name.items() if key and (key in n or n in key)), '')
            if not area:
                unresolved += 1
                area = previous  # the route stays where it was
            previous = area
            # A talk step with no entity of its own: the NPCs its text names.
            kind_name = KINDS.get(t.get('kind'), 'None')
            globs = '|'.join(t.get('metadataGlobs') or [])
            label = fix(t.get('label', ''))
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
                id=o['id'], chapter=CHAPTERS.index(chapter), branch=o.get('branch') or '', area=area,
                text=fix(o['text']), kind=kind_name, label=label,
                globs=globs, destination=t.get('destinationAreaCode') or '',
                boss=completion == 'BossDefeated', rewards=rewards, guidance=fix(t.get('guidance', '')),
                priority=priority, flags=([flag_row[n] for n in DONE_FLAGS.get(o['id'], [])] + [-1, -1])[:2]))

    used = {s['area'] for s in steps} | {s['destination'] for s in steps if s['destination']}
    campaign = [a for a in areas if a['Act'] in ('1', '2', '3', '4', '5', '6') or a['Id'] in used]
    out = [
        '#pragma once',
        '',
        '// Generated by scripts/gen_campaign_data.py from FurkanCodes/POE2Radar Campaign/Data (MIT, built from',
        '// domistae/poe2-leveling, MIT) and the PoE2 data export (WorldAreas). Do not edit by hand.',
        '',
        '#include <cstdint>',
        '',
        'namespace RadarCampaignData {',
        '',
        'enum class Kind : uint8_t { None, Npc, QuestObject, Boss, AreaTransition, Waypoint, NonSpatial };',
        '// Main story (red), a side step worth a reward (yellow), one without (gray).',
        'enum class Priority : uint8_t { Main, Useful, Skippable };',
        '',
        'struct Step {',
        '    const char* id;',
        '    uint8_t chapter;          // 0-3 Acts 1-4, 4 the Interludes',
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
        '};',
        '',
        'struct Area {',
        '    const char* code;',
        '    const char* name;',
        '    int enterFlag;            // QuestFlags row set on first entering, -1 = none',
        '    const char* connections;  // area codes, \'|\'-separated',
        '    bool town;',
        '    bool waypoint;',
        '};',
        '',
        f'inline constexpr Step kSteps[{len(steps)}] = {{',
    ]
    for s in steps:
        out.append(f'    {{{cstr(s["id"])}, {s["chapter"]}, {cstr(s["branch"])}, {cstr(s["area"])}, {cstr(s["text"])}, '
                   f'Kind::{s["kind"]}, {cstr(s["label"])}, {cstr(s["globs"])}, {cstr(s["destination"])}, '
                   f'{"true" if s["boss"] else "false"}, {cstr(s["rewards"])}, {cstr(s["guidance"])}, '
                   f'Priority::{s["priority"]}, {{{s["flags"][0]}, {s["flags"][1]}}}}},')
    out += ['};', '', f'inline constexpr Area kAreas[{len(campaign)}] = {{']
    for a in campaign:
        flag = (nums(a['FlagOnEntered']) or [-1])[0]
        conns = sorted({code_of[x] for x in nums(a['Connections']) if x in code_of})
        yes = lambda v: 'true' if v in ('1', 'True', 'true') else 'false'
        out.append(f'    {{{cstr(a["Id"])}, {cstr(a["Name"])}, {flag}, {cstr("|".join(conns))}, '
                   f'{yes(a["IsTown"])}, {yes(a["HasWaypoint"])}}},')
    out += ['};', '', '} // namespace RadarCampaignData', '']
    open(dst, 'w', encoding='utf-8', newline='\n').write('\n'.join(out))
    missing = sorted(c for c in used if c and c not in by_code)
    unused = sorted(set(DONE_FLAGS) - {s['id'] for s in steps})
    assert not unused, unused
    print(f'steps={len(steps)} areas={len(campaign)} area-by-name-or-inherited={unresolved} unknown-codes={missing}')


if __name__ == '__main__':
    main(*sys.argv[1:4])
