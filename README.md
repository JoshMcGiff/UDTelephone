# UDTelephone

A language-learning game built on the [UDGames](https://github.com/JoshMcGiff/UDGames) framework. Walk around a small
town, talk to the people who live there and take on quests, in English or Irish. Everything you write, and everything
the characters say, is checked for grammar with Universal Dependencies rule banks.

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
