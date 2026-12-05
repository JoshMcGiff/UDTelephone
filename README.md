# UDTelephone

<div align="center">

<a href="https://www.youtube.com/watch?v=aaBEIFi4cAw"><img src="https://img.youtube.com/vi/aaBEIFi4cAw/maxresdefault.jpg" alt="UDTelephone demo video" width="80%"></a>

**[▶️ Watch the demo video](https://www.youtube.com/watch?v=aaBEIFi4cAw)** &nbsp;·&nbsp; **[🎮 Download UDTelephone v1.0.0](https://github.com/JoshMcGiff/UDTelephone/releases/tag/v1.0.0)**

</div>

A language-learning game built on the [UDGames](https://github.com/JoshMcGiff/UDGames) framework. Walk around a small
town, talk to the people who live there and take on quests, in English or Irish. Everything you write, and everything
the characters say, is checked for grammar with Universal Dependencies rule banks.

## How it works

A quest, step by step: the player is sent to ask one character something, writes the answer to another, and each sentence is checked for form (grammar) and meaning.

<div align="center">
  <img src="./readme_assets/udtelephone_comic.png" alt="A quest in UDTelephone, step by step" width="100%">
</div>

Under the hood, every line goes through [UDGames](https://github.com/JoshMcGiff/UDGames):

<div align="center">
  <img src="./readme_assets/udgames_framework.png" alt="The UDGames framework: language packs, the check pipeline, and how UDTelephone uses it" width="100%">
</div>

## Running

The game needs its server running locally:

1. Set up [UDTelephone-server](https://github.com/JoshMcGiff/UDTelephone-server) (game API + language model) and start it.
2. Check <http://127.0.0.1:8000/health> says `"llm_reachable": true`.
3. Launch the game (a packaged build from Releases, or open `langgame.uproject` in Unreal Engine 5 and press Play).

Irish needs an English↔Irish translation model; see the server README.

## Authors

Josh McGiff (TEIC, University of Limerick) and Derek Hargitt (Independent)

*UDGames 1.0: Verifying the Grammar of User and LLM-Generated Text with Universal Dependencies for Low-Resource
Language-Learning Games*

## Licence

The game's code and original assets are MIT (see [LICENSE](LICENSE)). Third-party content keeps its own licence:

- `Content/StarterContent/`: Unreal Engine Starter Content, under the Unreal Engine EULA (for use with Unreal Engine).
- `Content/UI/Fonts/`: Nunito, under the SIL Open Font License 1.1.
