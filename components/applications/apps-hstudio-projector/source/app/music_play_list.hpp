#ifndef MUSIC_PLAY_LIST_HPP
#define MUSIC_PLAY_LIST_HPP
#include <cstdint>
#include <pthread.h>
#include <string>
#include <vector>
#include <unordered_set>

struct MusicPlayList {
	uint32_t playing_idx = 0;
	std::vector<std::string> music_play_list;
	pthread_rwlock_t rwlock;

	MusicPlayList() : music_play_list()
	{
		pthread_rwlock_init(&rwlock, NULL);
	}

	~MusicPlayList()
	{
		playing_idx = 0;
		pthread_rwlock_destroy(&rwlock);
	}

	void update_music_list(const std::unordered_set<std::string>& selected_music_list)
	{
		pthread_rwlock_wrlock(&rwlock);
		music_play_list.clear();
		for (auto it : selected_music_list) {
			music_play_list.push_back(it);
		}
		pthread_rwlock_unlock(&rwlock);
	}

	void clear()
	{
		pthread_rwlock_wrlock(&rwlock);
		music_play_list.clear();
		playing_idx = 0;
		pthread_rwlock_unlock(&rwlock);
	}

	std::string get_next_music()
	{
		std::string r;
		pthread_rwlock_rdlock(&rwlock);
		if (playing_idx < music_play_list.size()) {
			r = music_play_list[playing_idx];
			playing_idx = (playing_idx + 1) % music_play_list.size();
		} else {
			playing_idx = 0;
			r = music_play_list[playing_idx];
		}
		pthread_rwlock_unlock(&rwlock);
		return r;
	}
};

#endif