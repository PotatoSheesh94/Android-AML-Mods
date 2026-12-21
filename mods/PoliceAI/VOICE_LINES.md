# Police AI original LAPD1 voice-line script

These are original placeholder dialogue lines written for this mod. They are not extracted from or presented as Rockstar audio. They are dialogue scripts only. No audio recordings are included yet.

Use a calm, professional delivery for routine lines. Use urgency only when the situation warrants it. The runtime voice system must select lines contextually, apply per-line and per-category cooldowns, and avoid talking over another active line.

## Officer greetings

- LAPD_GREET_001: "Hey, officer. How's your shift going?"
- LAPD_GREET_002: "Good to see another unit out here."
- LAPD_GREET_003: "Stay safe out there."
- LAPD_GREET_004: "Everything quiet on your side?"

## Radio and dispatch

- LAPD_RADIO_001: "Dispatch, this is unit one. Radio check."
- LAPD_RADIO_002: "Copy that. I'm responding."
- LAPD_RADIO_003: "Unit one, show me available."
- LAPD_RADIO_004: "Dispatch, requesting another unit at my location."
- LAPD_RADIO_005: "Backup request received. I'll hold position."

## Team communication

- LAPD_TEAM_001: "I'll take this side. Keep an eye on the other."
- LAPD_TEAM_002: "Stay close. We'll check it together."
- LAPD_TEAM_003: "I've got your back."
- LAPD_TEAM_004: "Let's regroup before we move."
- LAPD_TEAM_005: "Area looks clear. Let's continue the patrol."

## Warnings and suspect interaction

- LAPD_WARN_001: "Police. Hold it right there."
- LAPD_WARN_002: "Stay where you are and keep your hands visible."
- LAPD_WARN_003: "Don't make any sudden moves."
- LAPD_WARN_004: "Take it easy. Let's talk about this."

## Pursuit and urgent response

- LAPD_PURSUIT_001: "Dispatch, I'm in pursuit. Requesting assistance."
- LAPD_PURSUIT_002: "Suspect is moving. Keep the channel clear."
- LAPD_PURSUIT_003: "Other units, move in and coordinate."
- LAPD_PURSUIT_004: "Watch your surroundings. Don't lose sight."

## Arrest and scene control

- LAPD_ARREST_001: "You're under arrest. Do not resist."
- LAPD_ARREST_002: "Keep your hands where I can see them."
- LAPD_ARREST_003: "Stay there until another unit arrives."
- LAPD_SCENE_001: "Let's secure the area."
- LAPD_SCENE_002: "Check the surroundings before we clear this call."

## Patrol and idle remarks

- LAPD_IDLE_001: "Quiet shift so far."
- LAPD_IDLE_002: "Keep your eyes open. Things can change quickly."
- LAPD_IDLE_003: "Let's make another pass through the area."
- LAPD_IDLE_004: "I'll check the next street."

## Vehicle communication

- LAPD_VEHICLE_001: "All right, let's move."
- LAPD_VEHICLE_002: "Take the next street and we'll check the area."
- LAPD_VEHICLE_003: "Pull over here. We'll continue on foot."
- LAPD_VEHICLE_004: "Watch the traffic. We have pedestrians nearby."

## Runtime requirements

- Do not play idle lines during combat, pursuit, arrest, or radio transmission.
- Do not repeat the same line until its cooldown expires.
- Apply randomized selection only among lines valid for the current event.
- Respect the user's voice mute and volume settings.
- If an audio asset is missing, skip it safely without crashing or blocking the event.
- Keep the player character's normal movement, camera, weapon, and vehicle controls untouched.
