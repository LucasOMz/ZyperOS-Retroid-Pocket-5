CHECKS += check-mp4file
#@ slots: 1
#| the albums straight in Music/ filed under their artists while MP4 plays one of them: the real
#| launcher in desk mode's dummy window against check-mp4quit's stand-in daemon, which says who each
#| is by once a song of the first plays; the others filed and the shelf read again while it plays,
#| that one left where its songs play from, and the daemon asked about it a few times, not without
#| a pause. Every wait is for an event, never a time

# The queue's own album was asked about again at each answer (file_album)
check-mp4file: native
	@python3 tools/mp4file-check.py
